<template>
  <div class="vlab" :style="vlabStyle">
    <header ref="topBarRef" class="vlab-top">
      <router-link class="vlab-home" to="/" aria-label="返回工作台">
        <n-icon size="18"><ChevronBackOutline /></n-icon>
      </router-link>
      <div class="vlab-title">
        <strong>车感训练</strong>
        <small>车辆运动原理 · 窄路与停车练习</small>
      </div>
      <n-tabs v-model:value="mode" type="segment" size="small" class="vlab-mode">
        <n-tab name="lab">原理实验室</n-tab>
        <n-tab name="lesson">课程</n-tab>
        <n-tab name="challenge">场景挑战</n-tab>
      </n-tabs>
      <div class="vlab-top-spacer" />
      <n-select v-model:value="presetId" :options="presetOptions" size="small" class="vlab-vehicle-select" />
      <n-button
        size="small"
        quaternary
        class="vlab-right-toggle"
        :type="showRightPanel ? 'primary' : 'default'"
        @click="showRightPanel = !showRightPanel"
      >
        参数/图层
      </n-button>
      <n-button size="small" quaternary @click="showHelp = !showHelp">操作说明</n-button>
      <button type="button" class="ss-cmdp-trigger" title="快速搜索工具 (⌘K)" aria-label="快速搜索工具" @click="openCommandPalette">
        <n-icon size="14"><SearchOutline /></n-icon>
        <kbd>⌘K</kbd>
      </button>
    </header>

    <div class="vlab-body">
      <!-- left panel -->
      <aside class="vlab-panel vlab-left">
        <template v-if="mode === 'lab'">
          <section class="card">
            <h3>核心原理</h3>
            <ol class="principles">
              <li><b>后轮不侧滑</b>：后轴中心只能沿车身方向前后移动。</li>
              <li><b>转向中心 ICR</b>：所有车轮的垂线交于后轴延长线上的同一点，整车绕它转动，R = L / tanδ。</li>
              <li><b>各点半径不同</b>：后内轮最小（内轮差），前外角最大（外摆），扫过的区域是一个圆环。</li>
              <li><b>横移 = 角度 × 距离</b>：横向位移只能来自“车身有角度时的前进或倒车”。</li>
            </ol>
          </section>

          <section class="card">
            <h3>场地与自定义场景</h3>
            <n-select v-model:value="labLayoutId" :options="layoutOptions" size="small" />
            <div class="row gap">
              <n-switch v-model:value="editObstacles" size="small" />
              <span class="muted">编辑障碍物（拖动空白处绘制，拖动可移动，双击删除）</span>
            </div>
            <div class="row gap wrap">
              <n-button size="small" @click="resetRun">回到起点</n-button>
              <n-button size="small" @click="setLabStart">设当前为起点</n-button>
              <n-button size="small" @click="clearTrail">清除轨迹</n-button>
              <n-button
                v-if="editObstacles"
                size="small"
                type="error"
                secondary
                :disabled="!selectedObstacle"
                @click="deleteSelectedObstacle"
              >
                删除选中障碍
              </n-button>
              <n-button size="small" :disabled="!userBoxes.length" @click="confirmClearUserBoxes">清空障碍</n-button>
            </div>
            <div class="row gap-sm">
              <n-input v-model:value="sceneNameInput" size="small" placeholder="自定义场景名称" @keyup.enter="saveCustomScene" />
              <n-button size="small" type="primary" secondary @click="saveCustomScene">保存</n-button>
            </div>
            <div v-if="customScenes.length" class="custom-scene-list">
              <div v-for="cs in customScenes" :key="cs.id" class="custom-scene-item">
                <button type="button" class="custom-scene-load" @click="loadCustomScene(cs)">
                  {{ cs.name }} <small class="muted">({{ cs.boxes.length }} 障碍)</small>
                </button>
                <button type="button" class="custom-scene-del" aria-label="删除" @click="confirmDeleteCustomScene(cs)">×</button>
              </div>
            </div>
          </section>

          <section class="card">
            <h3>技巧演示：平移</h3>
            <n-tabs v-model:value="shiftKind" type="segment" size="small">
              <n-tab name="s">S 弯平移</n-tab>
              <n-tab name="recip">原地往复平移</n-tab>
            </n-tabs>
            <div class="field">
              <label>横移量（正 = 向左）</label>
              <n-input-number v-model:value="shiftLateral" :step="0.1" :min="-3" :max="3" size="small">
                <template #suffix>m</template>
              </n-input-number>
            </div>
            <div v-if="shiftKind === 'recip'" class="field">
              <label>可用纵向空间</label>
              <n-input-number v-model:value="shiftRoom" :step="0.1" :min="0.3" :max="6" size="small">
                <template #suffix>m</template>
              </n-input-number>
            </div>
            <div class="formula">
              <template v-if="shiftKind === 's'">
                <div>d = 2R(1 − cosθ)，x = 2R·sinθ</div>
                <div class="muted">R = {{ f(shiftPlan.radius) }} m，每段转角 θ = {{ f(degOf(shiftPlan.theta), 1) }}°</div>
                <div class="muted">需要纵向距离 x = {{ f(shiftPlan.length) }} m</div>
              </template>
              <template v-else>
                <div>每轮横移 = 4R(1 − cosθ)，纵向净位移 = 0</div>
                <div class="muted">θ 受空间限制：2R·sinθ ≤ 可用空间</div>
                <div class="muted">
                  每段 θ = {{ f(degOf(shiftPlan.theta), 1) }}°，每轮 {{ f(shiftPlan.perCycle) }} m，共 {{ shiftPlan.cycles }} 轮（{{ shiftPlan.cycles * 4 }} 段）
                </div>
              </template>
              <div v-if="shiftPlan.note" class="warn">{{ shiftPlan.note }}</div>
            </div>
            <ol class="steps">
              <li v-for="(step, i) in shiftPlan.steps" :key="i" :class="{ active: script && script.index === i }">{{ step.label }}</li>
            </ol>
            <div class="row gap wrap">
              <n-button size="small" :type="showGhost ? 'primary' : 'default'" secondary @click="showGhost = !showGhost">预览路径</n-button>
              <n-button size="small" type="primary" :disabled="!!script" @click="playShift">从当前位置演示</n-button>
              <n-button v-if="script" size="small" @click="stopScript">停止</n-button>
            </div>
          </section>
        </template>

        <template v-else-if="mode === 'lesson'">
          <section class="card">
            <div class="row space-between">
              <h3>课程（{{ completedCount }} / {{ lessons.length }}）</h3>
            </div>
            <div class="scenario-list">
              <button
                v-for="(l, idx) in lessons"
                :key="l.id"
                type="button"
                class="scenario-item"
                :class="{ active: l.id === lessonId }"
                @click="lessonId = l.id"
              >
                <span class="scenario-name">{{ idx + 1 }}. {{ l.title }}</span>
                <span v-if="completedLessons[l.id]" class="done-mark">✔</span>
              </button>
            </div>
          </section>

          <section v-if="lesson" class="card">
            <div class="row space-between gap">
              <h3>{{ lessonIndex + 1 }}. {{ lesson.title }}</h3>
              <div class="row gap-sm">
                <n-button size="tiny" secondary :disabled="lessonIndex <= 0" @click="goLesson(-1)">上一课</n-button>
                <n-button size="tiny" secondary :disabled="lessonIndex >= lessons.length - 1" @click="goLesson(1)">下一课</n-button>
              </div>
            </div>
            <p v-for="(p, i) in lesson.body" :key="i" class="lesson-p">{{ p }}</p>
            <div v-if="lesson.formulas.length" class="formula">
              <div v-for="(fmItem, i) in lesson.formulas" :key="i" class="lesson-formula-row">
                <code>{{ fmItem.expr }}</code>
                <span class="muted">
                  {{ fmItem.note }}<template v-if="fmItem.value">{{ fmItem.note ? " · " : "" }}<b>{{ fmItem.value(vehicle) }}</b></template>
                </span>
              </div>
            </div>
            <div class="subhead">观察重点</div>
            <ul class="bullets muted">
              <li v-for="(o, i) in lesson.observe" :key="i">{{ o }}</li>
            </ul>
          </section>

          <section v-if="lesson" class="card">
            <h3>动画演示</h3>
            <div class="row gap wrap">
              <n-button
                v-for="(demo, i) in lesson.demos"
                :key="i"
                size="small"
                :type="demo.wrong ? 'warning' : 'primary'"
                secondary
                @click="playLessonDemo(demo)"
              >
                ▶ {{ demo.label }}
              </n-button>
              <n-button v-if="script" size="small" @click="stopScript">暂停 / 接管</n-button>
            </div>
            <ol v-if="activeDemoSteps.length" class="steps">
              <li v-for="(st, i) in activeDemoSteps" :key="i" :class="{ active: script && script.index === i }">{{ st.label }}</li>
            </ol>
            <small v-if="script" class="muted">按任意方向或油门键可随时接管控制</small>
          </section>

          <section v-if="lesson" class="card">
            <h3>小练习</h3>
            <p class="lesson-p">{{ lesson.exercise }}</p>
            <div class="row gap">
              <n-button size="small" type="primary" @click="resetRun">重来</n-button>
              <n-button size="small" :disabled="!segments.length" @click="undoSegment">撤销上一段</n-button>
            </div>
            <ul class="checks">
              <li v-for="c in checks" :key="c.label" :class="{ ok: c.ok }">
                <span>{{ c.ok ? "✔" : "○" }} {{ c.label }}</span>
                <b>{{ c.value }}</b>
              </li>
              <li :class="{ ok: collisions === 0 }">
                <span>{{ collisions === 0 ? "✔" : "✖" }} 无碰撞</span>
                <b>{{ collisions }} 次</b>
              </li>
            </ul>
            <div v-if="lessonPassed" class="result">
              <div>✔ 本课练习已完成！</div>
              <n-button v-if="lessonIndex < lessons.length - 1" size="tiny" type="primary" style="margin-top: 6px" @click="goLesson(1)">
                进入下一课
              </n-button>
            </div>
            <small v-else-if="demoUsedInRun" class="muted">当前为演示回放，点击「重来」自己完成练习</small>
          </section>
        </template>

        <template v-else>
          <section class="card">
            <h3>场景</h3>
            <div class="scenario-list">
              <button
                v-for="s in scenarios"
                :key="s.id"
                type="button"
                class="scenario-item"
                :class="{ active: s.id === scenarioId }"
                @click="scenarioId = s.id"
              >
                <span class="scenario-name">{{ s.title }}</span>
                <span class="stars">{{ starText(bestRecords[s.id]?.stars ?? -1) }}</span>
              </button>
            </div>
          </section>

          <section v-if="scenario" class="card">
            <h3>{{ scenario.title }}</h3>
            <p class="muted">{{ scenario.summary }}</p>
            <div class="tags">
              <n-tag v-for="skill in scenario.skills" :key="skill" size="small" round :bordered="false" type="info">{{ skill }}</n-tag>
            </div>
            <div v-for="p in scenario.params" :key="p.key" class="field">
              <label>{{ p.label }}：{{ currentParams[p.key] }} {{ p.unit }}</label>
              <n-slider
                :value="currentParams[p.key]"
                :min="p.min"
                :max="p.max"
                :step="p.step"
                @update:value="(val: number) => setParam(p.key, val)"
              />
            </div>
            <div class="row gap wrap">
              <n-button size="small" type="primary" @click="resetRun">重来</n-button>
              <n-button size="small" :disabled="!segments.length" @click="undoSegment">撤销上一段</n-button>
              <n-button
                v-if="scenario.reference"
                size="small"
                :type="showReference ? 'primary' : 'default'"
                secondary
                @click="showReference = !showReference"
              >
                参考解对比
              </n-button>
              <n-button v-if="scenario.reference" size="small" secondary :disabled="!!script" @click="playReference">
                ▶ 演示参考解
              </n-button>
              <n-button v-if="script" size="small" @click="stopScript">停止演示</n-button>
            </div>
            <ol v-if="activeDemoSteps.length && mode === 'challenge'" class="steps">
              <li v-for="(st, i) in activeDemoSteps" :key="i" :class="{ active: script && script.index === i }">{{ st.label }}</li>
            </ol>
          </section>

          <section v-if="scenario" class="card">
            <h3>目标</h3>
            <ul class="checks">
              <li v-for="c in checks" :key="c.label" :class="{ ok: c.ok }">
                <span>{{ c.ok ? "✔" : "○" }} {{ c.label }}</span>
                <b>{{ c.value }}</b>
              </li>
              <li :class="{ ok: collisions === 0 }">
                <span>{{ collisions === 0 ? "✔" : "✖" }} 无碰撞</span>
                <b>{{ collisions }} 次</b>
              </li>
            </ul>
            <div class="stat-row">
              <span>前进/后退段数 <b>{{ segments.length }}</b> / 三星 ≤ {{ par }}</span>
              <span>用时 <b>{{ f(elapsed, 1) }}s</b></span>
            </div>
            <div v-if="result" class="result" :class="{ fail: result.stars === 0 }">
              <div class="result-stars">{{ starText(result.stars) }}</div>
              <div>{{ result.stars === 0 ? "完成，但有碰撞" : "完成！" }} {{ result.moves }} 段 · {{ f(result.time, 1) }}s · {{ f(result.distance, 1) }}m</div>
              <n-button
                v-if="scenario.reference && !showReference"
                size="tiny"
                type="primary"
                secondary
                style="margin-top: 6px"
                @click="showReference = true"
              >
                叠加参考解对比
              </n-button>
            </div>
            <small v-else-if="demoUsedInRun" class="muted">当前为参考解演示，点击「重来」自己挑战</small>
          </section>

          <section v-if="scenario" class="card">
            <h3>原理</h3>
            <ul class="bullets">
              <li v-for="(t, i) in scenario.principle" :key="i">{{ t }}</li>
            </ul>
            <h3>操作提示</h3>
            <ul class="bullets muted">
              <li v-for="(t, i) in scenario.tips" :key="i">{{ t }}</li>
            </ul>
          </section>
        </template>

        <section class="card">
          <h3>车辆参数</h3>
          <div class="vehicle-grid">
            <div v-for="field in vehicleFields" :key="field.key" class="field compact">
              <label>{{ field.label }}</label>
              <n-input-number
                :value="(vehicle[field.key] as number)"
                :min="field.min"
                :max="field.max"
                :step="field.step"
                size="small"
                @update:value="(val: number | null) => setVehicleField(field.key, val)"
              />
            </div>
          </div>
          <p class="muted small">车长 {{ f(vehicleLength(vehicle)) }} m · 最小转弯半径（外前轮）{{ f(lockMetrics.outerFront) }} m</p>
        </section>
      </aside>

      <!-- stage -->
      <main ref="stageRef" class="vlab-stage">
        <canvas
          ref="canvasRef"
          class="vlab-canvas"
          :class="{ editing: editObstacles && mode === 'lab' }"
          @pointerdown="onCanvasDown"
          @pointermove="onCanvasMove"
          @pointerup="onCanvasUp"
          @pointercancel="onCanvasUp"
          @dblclick="onCanvasDblClick"
          @wheel.prevent="onWheel"
          @contextmenu.prevent
        />

        <div class="hud">
          <span class="gear" :class="gearClass">{{ gearLabel }}</span>
          <span>{{ f(Math.abs(velocity), 2) }} m/s</span>
          <span>车身 {{ f(degOf(relStart.dTheta), 1) }}°</span>
          <span v-if="nearest">最近 {{ f(nearest.distance) }} m</span>
        </div>

        <div class="view-tools">
          <n-button
            v-if="mode === 'lab' && editObstacles && selectedObstacle"
            size="tiny"
            type="error"
            @click="deleteSelectedObstacle"
          >
            删除障碍
          </n-button>
          <n-button size="tiny" secondary @click="zoom(1.25)">＋</n-button>
          <n-button size="tiny" secondary @click="zoom(0.8)">－</n-button>
          <n-button size="tiny" :type="follow ? 'primary' : 'default'" secondary @click="follow = !follow">跟随</n-button>
          <n-button size="tiny" secondary @click="fitView">全景</n-button>
        </div>

        <transition name="toast">
          <div v-if="toast" class="toast" :class="[toast.type, { 'with-replay': historyLength > 2 && !script }]">{{ toast.text }}</div>
        </transition>

        <div class="pedals">
          <button
            type="button"
            class="pedal forward"
            :class="{ active: pedal === 1 }"
            @pointerdown.prevent="pressPedal(1, $event)"
            @pointerup="releasePedal"
            @pointercancel="releasePedal"
            @lostpointercapture="releasePedal"
          >
            ▲ 前进
          </button>
          <button
            type="button"
            class="pedal reverse"
            :class="{ active: pedal === -1 }"
            @pointerdown.prevent="pressPedal(-1, $event)"
            @pointerup="releasePedal"
            @pointercancel="releasePedal"
            @lostpointercapture="releasePedal"
          >
            ▼ 倒车
          </button>
          <div class="nudge">
            <button type="button" @click="nudge(0.1)">+10cm</button>
            <button type="button" @click="nudge(-0.1)">−10cm</button>
          </div>
        </div>

        <div v-if="historyLength > 2 && !script" class="replay-bar">
          <button type="button" class="replay-btn" @click="toggleReplayPlay">{{ replayPlaying ? "⏸" : "▶" }}</button>
          <n-slider
            class="replay-slider"
            :value="replayCursor"
            :min="0"
            :max="historyLength - 1"
            :step="1"
            :tooltip="false"
            @update:value="scrubReplay"
          />
          <span class="replay-meta">{{ f(replayDistance, 1) }} m</span>
          <button v-if="isScrubbing" type="button" class="replay-resume" @click="resumeFromReplay">从此处继续</button>
          <button v-if="isScrubbing" type="button" class="replay-btn" @click="exitReplay">回末尾</button>
        </div>

        <div class="wheel-dock">
          <SteeringWheel
            v-model="wheelDeg"
            :max-deg="vehicle.lockTurns * 360"
            :front-wheel-deg="degOf(steer)"
            @dragging="wheelDragging = $event"
          />
          <div class="wheel-quick">
            <button type="button" @click="wheelDeg = vehicle.lockTurns * 360">左满</button>
            <button type="button" @click="wheelDeg = 0">回正</button>
            <button type="button" @click="wheelDeg = -vehicle.lockTurns * 360">右满</button>
          </div>
        </div>

        <div v-if="showHelp" class="help" @click="showHelp = false">
          <h4>操作说明</h4>
          <ul>
            <li><kbd>W</kbd>/<kbd>↑</kbd> 按住前进，<kbd>S</kbd>/<kbd>↓</kbd> 按住倒车，松开即停</li>
            <li><kbd>A</kbd>/<kbd>←</kbd> 向左打方向，<kbd>D</kbd>/<kbd>→</kbd> 向右打方向</li>
            <li><kbd>Space</kbd> 按住回正，<kbd>Shift</kbd> 按住微动（慢速、慢打方向）</li>
            <li><kbd>Q</kbd> 左打满，<kbd>E</kbd> 右打满，<kbd>R</kbd> 回到起点，<kbd>Z</kbd> 撤销上一段</li>
            <li>拖动画布平移视图，滚轮/双指缩放；方向盘可直接拖动，双击回正</li>
            <li>蓝色 = 前进预测扫掠区，橙色 = 倒车预测扫掠区，紫色 = 已扫过的区域</li>
          </ul>
          <small>点击关闭</small>
        </div>
      </main>

      <!-- right panel -->
      <div v-if="showRightPanel" class="vlab-right-backdrop" @click="showRightPanel = false" />
      <aside class="vlab-panel vlab-right" :class="{ 'is-open': showRightPanel }">
        <div class="vlab-right-drawer-bar">
          <strong>几何 · 图层 · 车速</strong>
          <n-button size="tiny" quaternary @click="showRightPanel = false">关闭</n-button>
        </div>
        <section class="card">
          <h3>转向几何（当前方向盘）</h3>
          <dl class="metrics">
            <dt>前轮转角 δ</dt>
            <dd>{{ f(degOf(Math.abs(steer)), 1) }}°</dd>
            <dt>后轴转弯半径 R</dt>
            <dd>{{ fm(metrics.radius) }}</dd>
            <dt>外前轮半径</dt>
            <dd>{{ fm(metrics.outerFront) }}</dd>
            <dt class="c-rear">内轮差</dt>
            <dd>{{ fm(metrics.innerWheelDiff) }}</dd>
            <dt class="c-swing">车头外摆</dt>
            <dd>{{ fm(metrics.frontSwing) }}</dd>
            <dt class="c-swing">车尾外摆</dt>
            <dd>{{ fm(metrics.tailSwing) }}</dd>
            <dt class="c-icr">扫掠圆环</dt>
            <dd>{{ Number.isFinite(metrics.sweptInner) ? `${f(metrics.sweptInner)} → ${f(metrics.sweptOuter)} m` : `宽 ${f(vehicle.width)} m` }}</dd>
          </dl>
          <p class="muted small">方向打满：R = {{ f(lockMetrics.radius) }} m，内轮差 {{ f(lockMetrics.innerWheelDiff) }} m，车头外摆 {{ f(lockMetrics.frontSwing) }} m</p>
        </section>

        <section class="card">
          <h3>位移（后轴中心）</h3>
          <dl class="metrics">
            <dt>相对起点 纵向</dt>
            <dd>{{ f(relStart.along) }} m</dd>
            <dt>相对起点 横向</dt>
            <dd>{{ f(relStart.lateral) }} m</dd>
            <dt>相对起点 车身角</dt>
            <dd>{{ f(degOf(relStart.dTheta), 1) }}°</dd>
            <dt>本段 {{ currentSegment ? (currentSegment.dir > 0 ? "前进" : "倒车") : "—" }}</dt>
            <dd>{{ currentSegment ? `${f(currentSegment.distance)} m` : "—" }}</dd>
            <dt>本段 横移 / 转角</dt>
            <dd>{{ f(relSegment.lateral) }} m / {{ f(degOf(relSegment.dTheta), 1) }}°</dd>
            <dt>段数 / 总里程</dt>
            <dd>{{ segments.length }} / {{ f(totalDistance, 1) }} m</dd>
            <dt>最近障碍</dt>
            <dd :class="nearestClass">{{ nearest ? `${f(nearest.distance)} m` : "> 3 m" }}</dd>
          </dl>
        </section>

        <section class="card">
          <h3>图层</h3>
          <div class="layer-list">
            <label v-for="item in layerItems" :key="item.key" class="layer-item">
              <n-switch v-model:value="layers[item.key]" size="small" />
              <span><i class="swatch" :style="{ background: item.color }" />{{ item.label }}</span>
            </label>
          </div>
          <div class="field">
            <label>预测距离：{{ predictDistance }} m</label>
            <n-slider v-model:value="predictDistance" :min="1" :max="15" :step="0.5" />
          </div>
          <div class="field">
            <label>车速：{{ speed }} m/s</label>
            <n-slider v-model:value="speed" :min="0.3" :max="3" :step="0.1" />
          </div>
        </section>

        <section class="card">
          <h3>公式速查</h3>
          <ul class="formula-list">
            <li><code>R = L / tanδ</code><span>后轴转弯半径</span></li>
            <li><code>Δθ = s / R</code><span>行驶 s 米转过的角度</span></li>
            <li><code>横移速度 = v · sinθ</code><span>横移只来自车身角度</span></li>
            <li><code>内轮差 = √((R−t/2)² + L²) − (R−t/2)</code><span>t 轮距</span></li>
            <li><code>外摆 = √((R+W/2)² + (L+F)²) − (R+W/2)</code><span>F 前悬</span></li>
            <li><code>尾摆 = √((R+W/2)² + B²) − (R+W/2)</code><span>B 后悬</span></li>
            <li><code>S 弯：d = 2R(1−cosθ)，x = 2R·sinθ</code><span>前方有空间时</span></li>
            <li><code>往复：每轮 4R(1−cosθ)</code><span>前后都没空间时</span></li>
          </ul>
        </section>
      </aside>
    </div>
  </div>
</template>

<script setup lang="ts">
import { computed, onBeforeUnmount, onMounted, reactive, ref, shallowRef, watch } from "vue";
import { ChevronBackOutline, SearchOutline } from "@vicons/ionicons5";
import { NButton, NIcon, NInput, NInputNumber, NSelect, NSlider, NSwitch, NTab, NTabs, NTag, useDialog } from "naive-ui";
import { RouterLink } from "vue-router";
import SteeringWheel from "./vehicle/SteeringWheel.vue";
import { normalizeAngle, pointInPolygon, rectPolygon, type ClosestPair, type Vec } from "./vehicle/geometry";
import {
  advance,
  bodyPolygon,
  curvature,
  deg,
  maxSteer,
  sampleArc,
  steerFromWheel,
  turnMetrics,
  vehicleLength,
  vehiclePresets,
  type Pose,
  type VehicleSpec,
} from "./vehicle/kinematics";
import { lessons, type LessonDemo } from "./vehicle/lessons";
import { planReciprocating, planSCurve, type ScriptStep } from "./vehicle/maneuvers";
import { VehicleRenderer, type Layers, type ViewState } from "./vehicle/renderer";
import { defaultParams, labLayouts, scenarios, type GoalCheck, type Obstacle, type World } from "./vehicle/scenarios";
import { moveWithCollision, nearestObstacle } from "./vehicle/sim";

// ---------------------------------------------------------------- persistence
const STORAGE_KEY = "space-station:vehicle-lab:v1";

interface BestRecord {
  stars: number;
  moves: number;
  time: number;
}

interface CustomScene {
  id: string;
  name: string;
  layoutId: string;
  start: Pose;
  boxes: Obstacle[];
}

interface Persisted {
  presetId?: string;
  custom?: VehicleSpec;
  mode?: "lab" | "lesson" | "challenge";
  labLayoutId?: string;
  lessonId?: string;
  completedLessons?: Record<string, boolean>;
  scenarioId?: string;
  params?: Record<string, Record<string, number>>;
  layers?: Partial<Layers>;
  predictDistance?: number;
  speed?: number;
  best?: Record<string, BestRecord>;
  customScenes?: CustomScene[];
}

function loadPersisted(): Persisted {
  try {
    return JSON.parse(localStorage.getItem(STORAGE_KEY) || "{}") as Persisted;
  } catch {
    return {};
  }
}

const saved = loadPersisted();

// ---------------------------------------------------------------- vehicle
const presetOptions = [...vehiclePresets.map((v) => ({ label: v.name, value: v.id })), { label: "自定义", value: "custom" }];
const presetId = ref<string>(saved.presetId ?? "compact");
const vehicle = ref<VehicleSpec>(
  presetId.value === "custom" && saved.custom
    ? { ...saved.custom }
    : { ...(vehiclePresets.find((v) => v.id === presetId.value) ?? vehiclePresets[1]) },
);

type VehicleNumberKey = "wheelbase" | "track" | "width" | "frontOverhang" | "rearOverhang" | "maxSteerDeg" | "lockTurns";
const vehicleFields: Array<{ key: VehicleNumberKey; label: string; min: number; max: number; step: number }> = [
  { key: "wheelbase", label: "轴距 L (m)", min: 1.8, max: 4.5, step: 0.05 },
  { key: "width", label: "车宽 W (m)", min: 1.4, max: 2.5, step: 0.05 },
  { key: "track", label: "轮距 t (m)", min: 1.2, max: 2.2, step: 0.05 },
  { key: "frontOverhang", label: "前悬 F (m)", min: 0.4, max: 1.6, step: 0.05 },
  { key: "rearOverhang", label: "后悬 B (m)", min: 0.4, max: 1.8, step: 0.05 },
  { key: "maxSteerDeg", label: "最大转角 (°)", min: 20, max: 50, step: 0.5 },
  { key: "lockTurns", label: "满舵圈数", min: 0.5, max: 2.5, step: 0.05 },
];

watch(presetId, (id) => {
  if (id === "custom") return;
  const preset = vehiclePresets.find((v) => v.id === id);
  if (preset) vehicle.value = { ...preset };
});

function setVehicleField(key: VehicleNumberKey, value: number | null) {
  if (value === null || !Number.isFinite(value)) return;
  vehicle.value = { ...vehicle.value, [key]: value, id: "custom", name: "自定义" };
  presetId.value = "custom";
}

// ---------------------------------------------------------------- mode / world
const mode = ref<"lab" | "lesson" | "challenge">(saved.mode ?? "lab");
const labLayoutId = ref<string>(saved.labLayoutId ?? "open");
const lessonId = ref<string>(saved.lessonId ?? lessons[0].id);
const completedLessons = reactive<Record<string, boolean>>({ ...(saved.completedLessons ?? {}) });
const lessonIndex = computed(() => Math.max(0, lessons.findIndex((l) => l.id === lessonId.value)));
const lesson = computed(() => lessons[lessonIndex.value] ?? lessons[0]);
const completedCount = computed(() => lessons.filter((l) => completedLessons[l.id]).length);
const lessonPassed = ref(false);
const demoUsedInRun = ref(false);
const activeDemoSteps = shallowRef<ScriptStep[]>([]);

function goLesson(delta: number) {
  const next = lessons[lessonIndex.value + delta];
  if (next) lessonId.value = next.id;
}

const scenarioId = ref<string>(saved.scenarioId ?? scenarios[0].id);
const layoutOptions = labLayouts.map((l) => ({ label: l.title, value: l.id }));
const scenarioParams = reactive<Record<string, Record<string, number>>>(
  Object.fromEntries(scenarios.map((s) => [s.id, { ...defaultParams(s), ...(saved.params?.[s.id] ?? {}) }])),
);
const scenario = computed(() => scenarios.find((s) => s.id === scenarioId.value) ?? scenarios[0]);
const currentParams = computed(() => scenarioParams[scenario.value.id]);
const par = computed(() => scenario.value.par(vehicle.value, currentParams.value));
const bestRecords = reactive<Record<string, BestRecord>>({ ...(saved.best ?? {}) });

function setParam(key: string, value: number) {
  scenarioParams[scenario.value.id][key] = Math.round(value * 100) / 100;
}

const world = shallowRef<World>(labLayouts[0].build(vehicle.value));
const userBoxes = ref<Obstacle[]>([]);
const editObstacles = ref(false);
const customScenes = ref<CustomScene[]>(saved.customScenes ?? []);
const sceneNameInput = ref("");

function setLabStart() {
  if (mode.value !== "lab") return;
  world.value = { ...world.value, start: { ...pose.value } };
  startPose.value = { ...pose.value };
  clearTrail();
  showToast("已将当前位置设为起点", "success");
}

function saveCustomScene() {
  const name = sceneNameInput.value.trim() || `场景 ${customScenes.value.length + 1}`;
  const item: CustomScene = {
    id: `scene-${Date.now()}`,
    name,
    layoutId: labLayoutId.value,
    start: { ...world.value.start },
    boxes: JSON.parse(JSON.stringify(userBoxes.value)) as Obstacle[],
  };
  customScenes.value = [item, ...customScenes.value];
  sceneNameInput.value = "";
  showToast(`已保存「${name}」`, "success");
}

function loadCustomScene(scene: CustomScene) {
  labLayoutId.value = scene.layoutId;
  const base = (labLayouts.find((l) => l.id === scene.layoutId) ?? labLayouts[0]).build(vehicle.value);
  world.value = { ...base, start: { ...scene.start } };
  userBoxes.value = JSON.parse(JSON.stringify(scene.boxes)) as Obstacle[];
  resetRun();
  fitView();
  showToast(`已载入「${scene.name}」`, "info");
}

const dialog = useDialog();
const showRightPanel = ref(false);

function openCommandPalette() {
  window.dispatchEvent(new CustomEvent("space-station:open-command-palette"));
}

function confirmClearUserBoxes() {
  if (!userBoxes.value.length) return;
  dialog.warning({
    title: "清空障碍物",
    content: `确认清空当前场地的 ${userBoxes.value.length} 个自定义障碍物？`,
    positiveText: "清空",
    negativeText: "取消",
    onPositiveClick: () => {
      userBoxes.value = [];
      selectedObstacle.value = null;
      updateDerived();
    },
  });
}

function deleteSelectedObstacle() {
  if (!selectedObstacle.value) return;
  userBoxes.value = userBoxes.value.filter((o) => o.id !== selectedObstacle.value);
  selectedObstacle.value = null;
  updateDerived();
}

function confirmDeleteCustomScene(scene: CustomScene) {
  dialog.warning({
    title: "删除自定义场景",
    content: `确认删除场景「${scene.name}」？此操作不可撤销。`,
    positiveText: "删除",
    negativeText: "取消",
    onPositiveClick: () => {
      deleteCustomScene(scene.id);
    },
  });
}

function deleteCustomScene(id: string) {
  customScenes.value = customScenes.value.filter((s) => s.id !== id);
}

const obstacles = computed<Obstacle[]>(() =>
  mode.value === "lab" ? [...world.value.obstacles, ...userBoxes.value] : world.value.obstacles,
);

// ---------------------------------------------------------------- driving state
const pose = shallowRef<Pose>({ x: 0, y: 0, theta: 0 });
const startPose = shallowRef<Pose>({ x: 0, y: 0, theta: 0 });
const wheelDeg = ref(0);
const wheelDragging = ref(false);
const velocity = ref(0);
const speed = ref(saved.speed ?? 1.0);
const pedal = ref(0);
const contact = ref(false);
const collisions = ref(0);
const totalDistance = ref(0);
const elapsed = ref(0);
const timerRunning = ref(false);

interface Segment {
  dir: number;
  startPose: Pose;
  historyIndex: number;
  distance: number;
}
interface HistoryFrame {
  pose: Pose;
  wheelDeg: number;
  distance: number;
}
const segments = ref<Segment[]>([]);
const currentSegment = computed(() => segments.value[segments.value.length - 1] ?? null);
let history: HistoryFrame[] = [];
const historyLength = ref(1);
const replayIndex = ref<number | null>(null);
const replayPlaying = ref(false);
let replayAccum = 0;

const isScrubbing = computed(() => replayIndex.value !== null && replayIndex.value < historyLength.value - 1);
const replayCursor = computed(() => (replayIndex.value === null ? Math.max(0, historyLength.value - 1) : replayIndex.value));
const replayDistance = computed(() => history[replayCursor.value]?.distance ?? totalDistance.value);

function scrubReplay(idx: number) {
  const clamped = Math.max(0, Math.min(history.length - 1, Math.round(idx)));
  replayPlaying.value = false;
  replayIndex.value = clamped >= history.length - 1 ? null : clamped;
  needsRender = true;
}

function toggleReplayPlay() {
  if (history.length <= 2) return;
  if (replayPlaying.value) {
    replayPlaying.value = false;
    return;
  }
  if (replayIndex.value === null || replayIndex.value >= history.length - 1) {
    replayIndex.value = 0;
  }
  replayAccum = 0;
  replayPlaying.value = true;
}

function exitReplay() {
  replayPlaying.value = false;
  replayIndex.value = null;
  needsRender = true;
}

function resumeFromReplay() {
  if (replayIndex.value === null) return;
  const idx = Math.max(0, Math.min(history.length - 1, replayIndex.value));
  const frame = history[idx];
  history = history.slice(0, idx + 1);
  historyLength.value = history.length;
  pose.value = { ...frame.pose };
  wheelDeg.value = frame.wheelDeg;
  totalDistance.value = frame.distance;
  segments.value = segments.value.filter((s) => s.historyIndex <= idx + 1);
  velocity.value = 0;
  contact.value = false;
  result.value = null;
  lessonPassed.value = false;
  goalHold = 0;
  exitReplay();
  updateDerived();
  showToast("已从该位置继续", "info");
}

const steer = computed(() => steerFromWheel(vehicle.value, wheelDeg.value));
const metrics = computed(() => turnMetrics(vehicle.value, steer.value));
const lockMetrics = computed(() => turnMetrics(vehicle.value, maxSteer(vehicle.value)));
const nearest = shallowRef<ClosestPair | null>(null);

function relative(p: Pose, ref0: Pose) {
  const dx = p.x - ref0.x;
  const dy = p.y - ref0.y;
  const c = Math.cos(ref0.theta);
  const s = Math.sin(ref0.theta);
  return { along: dx * c + dy * s, lateral: -dx * s + dy * c, dTheta: normalizeAngle(p.theta - ref0.theta) };
}
const relStart = computed(() => relative(pose.value, startPose.value));
const relSegment = computed(() => (currentSegment.value ? relative(pose.value, currentSegment.value.startPose) : { along: 0, lateral: 0, dTheta: 0 }));

const gearLabel = computed(() => (velocity.value > 0.01 || pedal.value > 0 ? "D" : velocity.value < -0.01 || pedal.value < 0 ? "R" : "P"));
const gearClass = computed(() => ({ d: gearLabel.value === "D", r: gearLabel.value === "R" }));
const nearestClass = computed(() => {
  const d = nearest.value?.distance ?? Infinity;
  return d < 0.2 ? "danger" : d < 0.5 ? "warn" : "";
});

// ---------------------------------------------------------------- layers
const layers = reactive<Layers>({
  grid: true,
  icr: true,
  predict: true,
  traces: true,
  sweptHistory: true,
  wheelTracks: true,
  nearest: true,
  ...(saved.layers ?? {}),
});
const layerItems: Array<{ key: keyof Layers; label: string; color: string }> = [
  { key: "icr", label: "转向中心 ICR 与半径", color: "#7a3fd0" },
  { key: "predict", label: "预测扫掠区（前进/倒车）", color: "linear-gradient(90deg,#2f7de1 50%,#e8802a 50%)" },
  { key: "traces", label: "关键点轨迹（外前角/内侧轮）", color: "#e8802a" },
  { key: "sweptHistory", label: "已扫过的区域", color: "rgba(130,80,200,0.5)" },
  { key: "wheelTracks", label: "车轮轨迹（蓝前 红后）", color: "linear-gradient(90deg,#1e6edc 50%,#d7323c 50%)" },
  { key: "nearest", label: "最近障碍距离", color: "#2c9b5a" },
  { key: "grid", label: "网格（1 m）", color: "#9aa7b3" },
];
const predictDistance = ref(saved.predictDistance ?? 5);

// ---------------------------------------------------------------- challenge evaluation
const checks = shallowRef<GoalCheck[]>([]);
interface RunResult {
  stars: number;
  moves: number;
  time: number;
  distance: number;
}
const result = ref<RunResult | null>(null);
let goalHold = 0;

function starText(stars: number) {
  if (stars < 0) return "";
  if (stars === 0) return "完成";
  return "★".repeat(stars) + "☆".repeat(3 - stars);
}

function finishRun() {
  const moves = segments.value.length;
  const stars = collisions.value > 0 ? 0 : moves <= par.value ? 3 : moves <= par.value + 2 ? 2 : 1;
  result.value = { stars, moves, time: elapsed.value, distance: totalDistance.value };
  timerRunning.value = false;
  const prev = bestRecords[scenario.value.id];
  if (!prev || stars > prev.stars || (stars === prev.stars && moves < prev.moves)) {
    bestRecords[scenario.value.id] = { stars, moves, time: elapsed.value };
  }
  showToast(stars > 0 ? `完成！${starText(stars)}` : "完成，但有碰撞", stars > 0 ? "success" : "warn");
}

// ---------------------------------------------------------------- toast
const toast = ref<{ text: string; type: string } | null>(null);
let toastTimer = 0;
function showToast(text: string, type = "info") {
  toast.value = { text, type };
  window.clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => (toast.value = null), 1800);
}

// ---------------------------------------------------------------- shift demo
const shiftKind = ref<"s" | "recip">("recip");
const shiftLateral = ref(0.6);
const shiftRoom = ref(1.2);
const showGhost = ref(true);
const shiftPlan = computed(() =>
  shiftKind.value === "s"
    ? planSCurve(vehicle.value, shiftLateral.value ?? 0)
    : planReciprocating(vehicle.value, shiftLateral.value ?? 0, shiftRoom.value ?? 1),
);

function scriptPath(start: Pose, steps: ScriptStep[]): Pose[] {
  const out: Pose[] = [start];
  let p = start;
  for (const st of steps) {
    if (Math.abs(st.distance) < 1e-6) continue;
    const arc = sampleArc(p, curvature(vehicle.value, st.steer), st.distance, 0.1, 0.05);
    out.push(...arc.slice(1));
    p = arc[arc.length - 1];
  }
  return out;
}

const showReference = ref(false);
const referencePath = computed(() => {
  if (mode.value !== "challenge" || !showReference.value || !scenario.value.reference) return null;
  const steps = scenario.value.reference(vehicle.value, world.value, currentParams.value);
  return steps ? scriptPath(world.value.start, steps) : null;
});

const ghostPath = computed(() => {
  if (script.value) return null;
  if (mode.value === "lab" && showGhost.value) return scriptPath(pose.value, shiftPlan.value.steps);
  if (mode.value === "challenge" && showReference.value) return referencePath.value;
  return null;
});

interface ScriptState {
  steps: ScriptStep[];
  index: number;
  phase: "steer" | "drive";
  remaining: number;
}
const script = ref<ScriptState | null>(null);

function playShift() {
  script.value = { steps: shiftPlan.value.steps, index: 0, phase: "steer", remaining: 0 };
}

function playLessonDemo(demo: LessonDemo) {
  resetRun();
  const steps = demo.plan(vehicle.value, world.value);
  if (!steps || !steps.length) {
    showToast("当前车辆参数下未能生成演示路径", "warn");
    return;
  }
  demoUsedInRun.value = true;
  activeDemoSteps.value = steps;
  script.value = { steps, index: 0, phase: "steer", remaining: 0 };
}

function playReference() {
  if (!scenario.value.reference) return;
  resetRun();
  const steps = scenario.value.reference(vehicle.value, world.value, currentParams.value);
  if (!steps || !steps.length) {
    showToast("当前参数下未能生成参考解", "warn");
    return;
  }
  demoUsedInRun.value = true;
  activeDemoSteps.value = steps;
  script.value = { steps, index: 0, phase: "steer", remaining: 0 };
}

function stopScript() {
  script.value = null;
  velocity.value = 0;
}

function wheelDegFor(steerRad: number) {
  return (steerRad / maxSteer(vehicle.value)) * vehicle.value.lockTurns * 360;
}

// ---------------------------------------------------------------- run control
function rebuildWorld() {
  if (mode.value === "lab") {
    world.value = (labLayouts.find((l) => l.id === labLayoutId.value) ?? labLayouts[0]).build(vehicle.value);
  } else if (mode.value === "lesson") {
    world.value = lesson.value.build(vehicle.value);
    Object.assign(layers, lesson.value.layers);
  } else {
    world.value = scenario.value.build(vehicle.value, currentParams.value);
  }
  activeDemoSteps.value = [];
  showReference.value = false;
  resetRun();
  fitView();
}

function resetRun() {
  script.value = null;
  exitReplay();
  pose.value = { ...world.value.start };
  startPose.value = { ...world.value.start };
  wheelDeg.value = 0;
  velocity.value = 0;
  contact.value = false;
  collisions.value = 0;
  totalDistance.value = 0;
  elapsed.value = 0;
  timerRunning.value = false;
  result.value = null;
  lessonPassed.value = false;
  demoUsedInRun.value = false;
  goalHold = 0;
  segments.value = [];
  history = [{ pose: { ...world.value.start }, wheelDeg: 0, distance: 0 }];
  historyLength.value = 1;
  updateDerived();
}

function clearTrail() {
  exitReplay();
  history = [{ pose: { ...pose.value }, wheelDeg: wheelDeg.value, distance: 0 }];
  historyLength.value = 1;
  segments.value = [];
  startPose.value = { ...pose.value };
  totalDistance.value = 0;
  needsRender = true;
}

function undoSegment() {
  const seg = segments.value[segments.value.length - 1];
  if (!seg) return;
  exitReplay();
  segments.value = segments.value.slice(0, -1);
  pose.value = { ...seg.startPose };
  history = history.slice(0, Math.max(1, seg.historyIndex));
  historyLength.value = history.length;
  totalDistance.value = Math.max(0, totalDistance.value - seg.distance);
  velocity.value = 0;
  contact.value = false;
  result.value = null;
  goalHold = 0;
  updateDerived();
}

function updateDerived() {
  nearest.value = nearestObstacle(vehicle.value, pose.value, obstacles.value, 3);
  if (mode.value === "challenge") {
    checks.value = scenario.value.evaluate(vehicle.value, pose.value, world.value, currentParams.value);
  } else if (mode.value === "lesson") {
    checks.value = lesson.value.evaluate(vehicle.value, pose.value, world.value, {
      moves: segments.value.length,
      collisions: collisions.value,
      start: startPose.value,
    });
  } else {
    checks.value = [];
  }
  needsRender = true;
}

/** Drive along the current arc by signed distance; returns true if blocked. */
function drive(ds: number): boolean {
  if (Math.abs(ds) < 1e-7) return false;
  const dir = ds > 0 ? 1 : -1;
  const segs = segments.value;
  if (!segs.length || segs[segs.length - 1].dir !== dir) {
    segments.value = [...segs, { dir, startPose: { ...pose.value }, historyIndex: history.length, distance: 0 }];
  }
  if (mode.value === "challenge" && !result.value) timerRunning.value = true;
  const r = moveWithCollision(vehicle.value, pose.value, steer.value, ds, obstacles.value);
  pose.value = r.pose;
  const moved = Math.abs(r.travelled);
  const seg = segments.value[segments.value.length - 1];
  seg.distance += moved;
  totalDistance.value += moved;
  const last = history[history.length - 1]?.pose;
  if (!last || Math.hypot(last.x - r.pose.x, last.y - r.pose.y) > 0.04 || Math.abs(last.theta - r.pose.theta) > 0.015) {
    history.push({ pose: { ...r.pose }, wheelDeg: wheelDeg.value, distance: totalDistance.value });
    historyLength.value = history.length;
  }
  if (r.blocked) {
    if (!contact.value) {
      collisions.value += 1;
      showToast("碰撞！车辆已停住", "danger");
    }
    contact.value = true;
    velocity.value = 0;
  } else if (moved > 1e-4) {
    contact.value = false;
  }
  updateDerived();
  return r.blocked;
}

function nudge(distance: number) {
  script.value = null;
  drive(distance);
}

// ---------------------------------------------------------------- input
const keys = new Set<string>();
const showHelp = ref(false);

function isTypingTarget(target: EventTarget | null) {
  const el = target as HTMLElement | null;
  if (!el) return false;
  return el.tagName === "INPUT" || el.tagName === "TEXTAREA" || el.isContentEditable;
}

function onKeyDown(event: KeyboardEvent) {
  if (event.key === "Escape") {
    if (showHelp.value) {
      showHelp.value = false;
      event.preventDefault();
      return;
    }
    if (showRightPanel.value) {
      showRightPanel.value = false;
      event.preventDefault();
      return;
    }
  }
  if (isTypingTarget(event.target) || event.metaKey || event.ctrlKey || event.altKey) return;
  const code = event.code;
  const driving = ["KeyW", "KeyS", "ArrowUp", "ArrowDown", "KeyA", "KeyD", "ArrowLeft", "ArrowRight", "Space"];
  if (driving.includes(code)) {
    event.preventDefault();
    if (script.value) stopScript();
  }
  if (event.repeat) {
    keys.add(code);
    return;
  }
  keys.add(code);
  if (code === "KeyQ") wheelDeg.value = vehicle.value.lockTurns * 360;
  else if (code === "KeyE") wheelDeg.value = -vehicle.value.lockTurns * 360;
  else if (code === "KeyR") resetRun();
  else if (code === "KeyZ") undoSegment();
}

function onKeyUp(event: KeyboardEvent) {
  keys.delete(event.code);
}

function onBlur() {
  keys.clear();
  pedal.value = 0;
}

function pressPedal(dir: number, event: PointerEvent) {
  const el = event.currentTarget as HTMLElement | null;
  try {
    el?.setPointerCapture?.(event.pointerId);
  } catch {
    // ignore pointer capture failures on synthetic events
  }
  if (script.value) stopScript();
  pedal.value = dir;
}

function releasePedal(event?: PointerEvent) {
  if (event) {
    const el = event.currentTarget as HTMLElement | null;
    if (el?.hasPointerCapture?.(event.pointerId)) {
      try {
        el.releasePointerCapture(event.pointerId);
      } catch {
        // ignore
      }
    }
  }
  pedal.value = 0;
}

// ---------------------------------------------------------------- view / canvas
const stageRef = ref<HTMLElement | null>(null);
const canvasRef = ref<HTMLCanvasElement | null>(null);
const follow = ref(false);
const view: ViewState = { cx: 0, cy: 0, scale: 30 };
let renderer: VehicleRenderer | null = null;
let needsRender = true;
let resizeObserver: ResizeObserver | null = null;
let topBarObserver: ResizeObserver | null = null;
const topBarRef = ref<HTMLElement | null>(null);
const topBarHeight = ref(0);
const vlabStyle = computed(() =>
  topBarHeight.value > 0 ? { "--vlab-top-height": `${topBarHeight.value}px` } : undefined,
);

function fitView() {
  if (!renderer) return;
  const w = world.value.view;
  const size = Math.max(200, Math.min(renderer.width, renderer.height));
  view.cx = w.x;
  view.cy = w.y;
  view.scale = size / w.span;
  needsRender = true;
}

function zoom(factor: number, anchor?: { sx: number; sy: number }) {
  if (!renderer) return;
  const next = Math.max(4, Math.min(400, view.scale * factor));
  if (anchor) {
    const before = renderer.toWorldPoint(view, anchor.sx, anchor.sy);
    view.scale = next;
    const after = renderer.toWorldPoint(view, anchor.sx, anchor.sy);
    view.cx += before.x - after.x;
    view.cy += before.y - after.y;
  } else {
    view.scale = next;
  }
  needsRender = true;
}

function onWheel(event: WheelEvent) {
  const rect = canvasRef.value!.getBoundingClientRect();
  zoom(Math.exp(-event.deltaY * 0.0015), { sx: event.clientX - rect.left, sy: event.clientY - rect.top });
}

type DragMode =
  | { kind: "pan"; lastX: number; lastY: number }
  | { kind: "move"; id: string; last: Vec }
  | { kind: "create"; anchor: Vec; current: Vec }
  | { kind: "pinch" };
let drag: DragMode | null = null;
const pointers = new Map<number, { x: number; y: number }>();
let pinchDistance = 0;
const selectedObstacle = ref<string | null>(null);
const draftBox = shallowRef<Obstacle | null>(null);

function localPoint(event: PointerEvent | MouseEvent) {
  const rect = canvasRef.value!.getBoundingClientRect();
  return { sx: event.clientX - rect.left, sy: event.clientY - rect.top };
}

function boxAt(p: Vec) {
  for (let i = userBoxes.value.length - 1; i >= 0; i -= 1) {
    if (pointInPolygon(p, userBoxes.value[i].poly)) return userBoxes.value[i];
  }
  return null;
}

function boxFromCorners(a: Vec, b: Vec, id = "draft"): Obstacle {
  return {
    id,
    kind: "box",
    poly: rectPolygon((a.x + b.x) / 2, (a.y + b.y) / 2, Math.max(0.1, Math.abs(b.x - a.x)), Math.max(0.1, Math.abs(b.y - a.y))),
  };
}

function onCanvasDown(event: PointerEvent) {
  if (!renderer) return;
  canvasRef.value?.setPointerCapture(event.pointerId);
  const { sx, sy } = localPoint(event);
  pointers.set(event.pointerId, { x: sx, y: sy });
  if (pointers.size === 2) {
    const [a, b] = [...pointers.values()];
    pinchDistance = Math.hypot(a.x - b.x, a.y - b.y);
    drag = { kind: "pinch" };
    draftBox.value = null;
    return;
  }
  const p = renderer.toWorldPoint(view, sx, sy);
  if (mode.value === "lab" && editObstacles.value && event.button === 0) {
    const hit = boxAt(p);
    if (hit) {
      selectedObstacle.value = hit.id;
      drag = { kind: "move", id: hit.id, last: p };
    } else {
      selectedObstacle.value = null;
      drag = { kind: "create", anchor: p, current: p };
    }
    needsRender = true;
    return;
  }
  drag = { kind: "pan", lastX: sx, lastY: sy };
}

function onCanvasMove(event: PointerEvent) {
  if (!renderer || !pointers.has(event.pointerId)) return;
  const { sx, sy } = localPoint(event);
  pointers.set(event.pointerId, { x: sx, y: sy });
  if (!drag) return;
  if (drag.kind === "pinch" && pointers.size >= 2) {
    const [a, b] = [...pointers.values()];
    const d = Math.hypot(a.x - b.x, a.y - b.y);
    if (pinchDistance > 0) zoom(d / pinchDistance, { sx: (a.x + b.x) / 2, sy: (a.y + b.y) / 2 });
    pinchDistance = d;
    return;
  }
  if (drag.kind === "pan") {
    view.cx -= (sx - drag.lastX) / view.scale;
    view.cy += (sy - drag.lastY) / view.scale;
    drag.lastX = sx;
    drag.lastY = sy;
    follow.value = false;
    needsRender = true;
    return;
  }
  const p = renderer.toWorldPoint(view, sx, sy);
  if (drag.kind === "move") {
    const dx = p.x - drag.last.x;
    const dy = p.y - drag.last.y;
    const id = drag.id;
    userBoxes.value = userBoxes.value.map((o) => (o.id === id ? { ...o, poly: o.poly.map((q) => ({ x: q.x + dx, y: q.y + dy })) } : o));
    drag.last = p;
    updateDerived();
  } else if (drag.kind === "create") {
    drag.current = p;
    draftBox.value = boxFromCorners(drag.anchor, p);
    needsRender = true;
  }
}

let boxSeed = 0;
function onCanvasUp(event: PointerEvent) {
  pointers.delete(event.pointerId);
  if (drag?.kind === "create") {
    const { anchor, current } = drag;
    const tiny = Math.abs(current.x - anchor.x) < 0.15 && Math.abs(current.y - anchor.y) < 0.15;
    boxSeed += 1;
    const box = tiny
      ? boxFromCorners({ x: anchor.x - 0.5, y: anchor.y - 0.5 }, { x: anchor.x + 0.5, y: anchor.y + 0.5 }, `user-${boxSeed}`)
      : boxFromCorners(anchor, current, `user-${boxSeed}`);
    if (!bodyPolygon(vehicle.value, pose.value).some((q) => pointInPolygon(q, box.poly)) && !box.poly.some((q) => pointInPolygon(q, bodyPolygon(vehicle.value, pose.value)))) {
      userBoxes.value = [...userBoxes.value, box];
      selectedObstacle.value = box.id;
    } else {
      showToast("障碍物不能和车辆重叠", "warn");
    }
    draftBox.value = null;
    updateDerived();
  }
  if (pointers.size < 2 && drag?.kind === "pinch") drag = null;
  if (pointers.size === 0) drag = null;
}

function onCanvasDblClick(event: MouseEvent) {
  if (!renderer || mode.value !== "lab" || !editObstacles.value) return;
  const { sx, sy } = localPoint(event);
  const hit = boxAt(renderer.toWorldPoint(view, sx, sy));
  if (hit) {
    userBoxes.value = userBoxes.value.filter((o) => o.id !== hit.id);
    selectedObstacle.value = null;
    updateDerived();
  }
}

function onKeyDelete(event: KeyboardEvent) {
  if ((event.code === "Delete" || event.code === "Backspace") && selectedObstacle.value && !isTypingTarget(event.target)) {
    userBoxes.value = userBoxes.value.filter((o) => o.id !== selectedObstacle.value);
    selectedObstacle.value = null;
    updateDerived();
  }
}

// ---------------------------------------------------------------- main loop
let raf = 0;
let lastTime = 0;

function approach(current: number, target: number, maxDelta: number) {
  if (Math.abs(target - current) <= maxDelta) return target;
  return current + Math.sign(target - current) * maxDelta;
}

function tick(time: number) {
  const dt = lastTime ? Math.min(0.05, (time - lastTime) / 1000) : 0;
  lastTime = time;
  const fine = keys.has("ShiftLeft") || keys.has("ShiftRight");
  const maxWheel = vehicle.value.lockTurns * 360;
  const steerRate = fine ? 150 : 420;

  if (replayPlaying.value) {
    replayAccum += dt * 25;
    if (replayAccum >= 1) {
      const adv = Math.floor(replayAccum);
      replayAccum -= adv;
      const next = (replayIndex.value ?? 0) + adv;
      if (next >= history.length - 1) {
        replayIndex.value = null;
        replayPlaying.value = false;
      } else {
        replayIndex.value = next;
      }
      needsRender = true;
    }
  } else if (script.value) {
    runScript(dt);
  } else {
    // steering
    if (!wheelDragging.value) {
      const left = keys.has("KeyA") || keys.has("ArrowLeft");
      const right = keys.has("KeyD") || keys.has("ArrowRight");
      if (left !== right) {
        if (isScrubbing.value) exitReplay();
        wheelDeg.value = Math.max(-maxWheel, Math.min(maxWheel, wheelDeg.value + (left ? 1 : -1) * steerRate * dt));
      } else if (keys.has("Space")) {
        if (isScrubbing.value) exitReplay();
        wheelDeg.value = approach(wheelDeg.value, 0, steerRate * 1.5 * dt);
      }
    }
    // throttle
    const fwd = keys.has("KeyW") || keys.has("ArrowUp") || pedal.value > 0;
    const rev = keys.has("KeyS") || keys.has("ArrowDown") || pedal.value < 0;
    const dir = fwd === rev ? 0 : fwd ? 1 : -1;
    if (dir !== 0 && isScrubbing.value) exitReplay();
    const target = dir * speed.value * (fine ? 0.3 : 1);
    const accel = dir === 0 || Math.sign(target) !== Math.sign(velocity.value) ? 8 : 3;
    velocity.value = approach(velocity.value, target, accel * dt);
    if (Math.abs(velocity.value) > 1e-4) drive(velocity.value * dt);
  }

  if (timerRunning.value) elapsed.value += dt;

  if (mode.value === "challenge" && !result.value && !demoUsedInRun.value && !script.value && segments.value.length) {
    const idle = Math.abs(velocity.value) < 0.01 && pedal.value === 0;
    if (idle && checks.value.length && checks.value.every((c) => c.ok)) {
      goalHold += dt;
      if (goalHold > 0.6) finishRun();
    } else {
      goalHold = 0;
    }
  } else if (mode.value === "lesson" && !lessonPassed.value && !demoUsedInRun.value && !script.value && segments.value.length) {
    const idle = Math.abs(velocity.value) < 0.01 && pedal.value === 0;
    if (idle && collisions.value === 0 && checks.value.length && checks.value.every((c) => c.ok)) {
      goalHold += dt;
      if (goalHold > 0.5) {
        lessonPassed.value = true;
        completedLessons[lesson.value.id] = true;
        showToast("本课练习完成！", "success");
      }
    } else {
      goalHold = 0;
    }
  }

  if (follow.value) {
    const center = advance(pose.value, 0, vehicle.value.wheelbase / 2);
    const k = Math.min(1, dt * 6);
    if (Math.abs(center.x - view.cx) > 1e-3 || Math.abs(center.y - view.cy) > 1e-3) {
      view.cx += (center.x - view.cx) * k;
      view.cy += (center.y - view.cy) * k;
      needsRender = true;
    }
  }

  if (needsRender) render();
  raf = requestAnimationFrame(tick);
}

function runScript(dt: number) {
  const s = script.value!;
  const step = s.steps[s.index];
  if (!step) {
    script.value = null;
    velocity.value = 0;
    showToast("演示完成", "success");
    return;
  }
  if (s.phase === "steer") {
    const target = wheelDegFor(step.steer);
    wheelDeg.value = approach(wheelDeg.value, target, 420 * dt);
    if (Math.abs(wheelDeg.value - target) < 0.01) {
      s.phase = "drive";
      s.remaining = step.distance;
    }
    return;
  }
  const v = Math.min(speed.value, 1.2);
  const ds = Math.sign(s.remaining) * Math.min(Math.abs(s.remaining), v * dt);
  velocity.value = ds / Math.max(dt, 1e-6);
  const blocked = drive(ds);
  s.remaining -= ds;
  if (blocked) {
    script.value = null;
    velocity.value = 0;
    return;
  }
  if (Math.abs(s.remaining) < 1e-6) {
    velocity.value = 0;
    s.index += 1;
    s.phase = "steer";
  }
}

function render() {
  if (!renderer) return;
  needsRender = false;
  const obs = draftBox.value ? [...obstacles.value, draftBox.value] : obstacles.value;
  const scrubbing = isScrubbing.value;
  const frame = scrubbing ? history[replayCursor.value] : null;
  const renderPose = frame ? frame.pose : pose.value;
  const renderSteer = frame ? steerFromWheel(vehicle.value, frame.wheelDeg) : steer.value;
  const renderHistory = (scrubbing ? history.slice(0, replayCursor.value + 1) : history).map((h) => h.pose);
  renderer.render(view, {
    vehicle: vehicle.value,
    pose: renderPose,
    steer: renderSteer,
    world: { ...world.value, obstacles: obs },
    history: renderHistory,
    layers,
    predictDistance: predictDistance.value,
    nearest: scrubbing ? nearestObstacle(vehicle.value, renderPose, obs, 3) : nearest.value,
    contact: scrubbing ? false : contact.value,
    goalReached: checks.value.length > 0 && checks.value.every((c) => c.ok),
    selectedObstacle: mode.value === "lab" && editObstacles.value ? selectedObstacle.value : null,
    ghostPath: ghostPath.value,
    driveDir: Math.sign(velocity.value) || pedal.value || 1,
  });
}

// ---------------------------------------------------------------- watchers
watch([mode, labLayoutId, lessonId, scenarioId], () => rebuildWorld());
watch(currentParams, () => rebuildWorld(), { deep: true });
watch(vehicle, () => rebuildWorld(), { deep: true });
watch([wheelDeg, layers, predictDistance, ghostPath, editObstacles, selectedObstacle, showReference], () => (needsRender = true), { deep: true });
watch(userBoxes, () => updateDerived());

watch(
  [presetId, vehicle, mode, labLayoutId, lessonId, completedLessons, scenarioId, scenarioParams, layers, predictDistance, speed, bestRecords, customScenes],
  () => {
    const data: Persisted = {
      presetId: presetId.value,
      custom: presetId.value === "custom" ? vehicle.value : undefined,
      mode: mode.value,
      labLayoutId: labLayoutId.value,
      lessonId: lessonId.value,
      completedLessons: { ...completedLessons },
      scenarioId: scenarioId.value,
      params: JSON.parse(JSON.stringify(scenarioParams)),
      layers: { ...layers },
      predictDistance: predictDistance.value,
      speed: speed.value,
      best: JSON.parse(JSON.stringify(bestRecords)),
      customScenes: JSON.parse(JSON.stringify(customScenes.value)),
    };
    try {
      localStorage.setItem(STORAGE_KEY, JSON.stringify(data));
    } catch {
      // ignore storage quota/privacy errors
    }
  },
  { deep: true },
);

onMounted(() => {
  renderer = new VehicleRenderer(canvasRef.value!);
  const stage = stageRef.value!;
  const applySize = () => {
    const rect = stage.getBoundingClientRect();
    const first = renderer!.width === 0;
    renderer!.resize(rect.width, rect.height);
    if (first) fitView();
    needsRender = true;
  };
  resizeObserver = new ResizeObserver(applySize);
  resizeObserver.observe(stage);
  applySize();
  if (topBarRef.value && typeof ResizeObserver !== "undefined") {
    const syncTopHeight = () => {
      topBarHeight.value = topBarRef.value?.getBoundingClientRect().height ?? 0;
    };
    syncTopHeight();
    topBarObserver = new ResizeObserver(syncTopHeight);
    topBarObserver.observe(topBarRef.value);
  }
  rebuildWorld();
  window.addEventListener("keydown", onKeyDown);
  window.addEventListener("keydown", onKeyDelete);
  window.addEventListener("keyup", onKeyUp);
  window.addEventListener("blur", onBlur);
  raf = requestAnimationFrame(tick);
});

onBeforeUnmount(() => {
  cancelAnimationFrame(raf);
  resizeObserver?.disconnect();
  topBarObserver?.disconnect();
  window.removeEventListener("keydown", onKeyDown);
  window.removeEventListener("keydown", onKeyDelete);
  window.removeEventListener("keyup", onKeyUp);
  window.removeEventListener("blur", onBlur);
  window.clearTimeout(toastTimer);
});

// ---------------------------------------------------------------- formatting
function f(n: number, digits = 2) {
  if (!Number.isFinite(n)) return "∞";
  return (Math.abs(n) < 0.5 * 10 ** -digits ? 0 : n).toFixed(digits);
}

function fm(n: number) {
  return Number.isFinite(n) ? `${f(n)} m` : "∞（直行）";
}

function degOf(r: number) {
  return deg(r);
}
</script>

<style scoped>
.vlab {
  height: 100dvh;
  display: flex;
  flex-direction: column;
  background: #eef2f5;
  color: #1e2b35;
}

.vlab-top {
  display: flex;
  align-items: center;
  gap: 12px;
  padding: calc(8px + env(safe-area-inset-top, 0px)) 14px 8px;
  border-bottom: 1px solid rgba(48, 67, 86, 0.12);
  background: rgba(255, 255, 255, 0.86);
  backdrop-filter: blur(10px);
  flex-wrap: wrap;
}

.vlab-home {
  display: inline-flex;
  align-items: center;
  justify-content: center;
  width: 32px;
  height: 32px;
  border-radius: 8px;
  color: #26313b;
  background: rgba(38, 49, 59, 0.06);
}

.vlab-title {
  display: flex;
  flex-direction: column;
  line-height: 1.2;
}

.vlab-title strong {
  font-size: 15px;
}

.vlab-title small {
  font-size: 11px;
  color: #6b7885;
}

.vlab-mode {
  width: 280px;
}

.vlab-top-spacer {
  flex: 1;
}

.vlab-vehicle-select {
  width: 130px;
}

.vlab-right-toggle {
  display: none;
}

.vlab-right-backdrop {
  display: none;
}

.vlab-right-drawer-bar {
  display: none;
  align-items: center;
  justify-content: space-between;
  padding: 2px 4px;
  font-size: 13px;
  color: #24384a;
}

.vlab-body {
  flex: 1;
  min-height: 0;
  display: grid;
  grid-template-columns: 300px minmax(0, 1fr) 280px;
}

.vlab-panel {
  overflow-y: auto;
  padding: 10px;
  display: flex;
  flex-direction: column;
  gap: 10px;
}

.card {
  background: #fff;
  border-radius: 10px;
  padding: 12px;
  box-shadow: 0 1px 2px rgba(20, 35, 50, 0.06);
  display: flex;
  flex-direction: column;
  gap: 8px;
  font-size: 13px;
}

.card h3 {
  margin: 0;
  font-size: 13px;
  font-weight: 650;
  color: #24384a;
}

.muted {
  color: #6b7885;
}

.small {
  font-size: 12px;
  margin: 0;
}

.warn {
  color: #c66a12;
}

.danger {
  color: #d8342a;
  font-weight: 650;
}

.row {
  display: flex;
  align-items: center;
}

.space-between {
  justify-content: space-between;
}

.gap {
  gap: 8px;
}

.gap-sm {
  gap: 4px;
}

.wrap {
  flex-wrap: wrap;
}

.done-mark {
  color: #1e8a4c;
  font-weight: 700;
}

.lesson-p {
  margin: 0;
  line-height: 1.6;
  color: #2c3a46;
}

.lesson-formula-row {
  display: flex;
  flex-direction: column;
  padding: 2px 0;
}

.lesson-formula-row code {
  font-family: "SF Mono", Menlo, Consolas, monospace;
  font-size: 12px;
  color: #24384a;
}

.subhead {
  font-size: 12px;
  font-weight: 650;
  color: #4b5a68;
  margin-top: 2px;
}

.principles {
  margin: 0;
  padding-left: 18px;
  display: flex;
  flex-direction: column;
  gap: 6px;
  line-height: 1.5;
}

.field {
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.field label {
  font-size: 12px;
  color: #4b5a68;
}

.formula {
  background: #f5f7fa;
  border-radius: 8px;
  padding: 8px 10px;
  font-size: 12px;
  line-height: 1.6;
}

.formula > div:first-child {
  font-family: "SF Mono", Menlo, Consolas, monospace;
  color: #24384a;
}

.steps {
  margin: 0;
  padding-left: 20px;
  font-size: 12px;
  color: #4b5a68;
  line-height: 1.6;
  max-height: 160px;
  overflow-y: auto;
}

.steps li.active {
  color: #1b5bb0;
  font-weight: 650;
}

.scenario-list {
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.scenario-item {
  display: flex;
  justify-content: space-between;
  align-items: center;
  border: 1px solid transparent;
  background: #f5f7fa;
  border-radius: 8px;
  padding: 8px 10px;
  cursor: pointer;
  text-align: left;
  color: inherit;
}

.scenario-item.active {
  border-color: #2f7de1;
  background: #eaf2fd;
}

.scenario-name {
  font-weight: 600;
}

.stars {
  color: #e8a21a;
  letter-spacing: 1px;
}

.tags {
  display: flex;
  gap: 6px;
  flex-wrap: wrap;
}

.checks {
  list-style: none;
  margin: 0;
  padding: 0;
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.checks li {
  display: flex;
  justify-content: space-between;
  color: #6b7885;
}

.checks li.ok {
  color: #1e8a4c;
}

.stat-row {
  display: flex;
  justify-content: space-between;
  font-size: 12px;
  color: #4b5a68;
}

.result {
  background: #e8f6ee;
  color: #1e6a3e;
  border-radius: 8px;
  padding: 8px 10px;
  text-align: center;
}

.result.fail {
  background: #fdf1e4;
  color: #9a5410;
}

.result-stars {
  font-size: 20px;
  color: #e8a21a;
}

.bullets {
  margin: 0;
  padding-left: 18px;
  line-height: 1.55;
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.vehicle-grid {
  display: grid;
  grid-template-columns: 1fr 1fr;
  gap: 6px 8px;
}

.field.compact label {
  font-size: 11px;
}

.vlab-stage {
  position: relative;
  min-width: 0;
  min-height: 0;
  overflow: hidden;
}

.vlab-canvas {
  position: absolute;
  inset: 0;
  width: 100%;
  height: 100%;
  touch-action: none;
  cursor: grab;
  display: block;
}

.vlab-canvas.editing {
  cursor: crosshair;
}

.hud {
  position: absolute;
  top: 10px;
  left: 10px;
  display: flex;
  gap: 10px;
  align-items: center;
  padding: 6px 10px;
  border-radius: 8px;
  background: rgba(255, 255, 255, 0.88);
  font-size: 12px;
  font-variant-numeric: tabular-nums;
  pointer-events: none;
}

.gear {
  display: inline-flex;
  justify-content: center;
  width: 22px;
  height: 22px;
  align-items: center;
  border-radius: 6px;
  background: #e2e7ec;
  font-weight: 700;
}

.gear.d {
  background: #2f7de1;
  color: #fff;
}

.gear.r {
  background: #e8802a;
  color: #fff;
}

.view-tools {
  position: absolute;
  top: 10px;
  right: 10px;
  display: flex;
  gap: 4px;
}

.toast {
  position: absolute;
  top: 52px;
  left: 50%;
  transform: translateX(-50%);
  padding: 8px 16px;
  border-radius: 8px;
  font-weight: 600;
  background: #26313b;
  color: #fff;
  pointer-events: none;
  z-index: 8;
  max-width: calc(100% - 24px);
  text-align: center;
}

.toast.danger {
  background: #d8342a;
}

.toast.success {
  background: #1e8a4c;
}

.toast.warn {
  background: #c66a12;
}

.toast-enter-active,
.toast-leave-active {
  transition: opacity 0.2s, transform 0.2s;
}

.toast-enter-from,
.toast-leave-to {
  opacity: 0;
  transform: translate(-50%, -6px);
}

.pedals {
  position: absolute;
  left: 12px;
  bottom: calc(12px + env(safe-area-inset-bottom, 0px));
  display: flex;
  flex-direction: column;
  gap: 6px;
  user-select: none;
}

.pedal {
  width: 96px;
  height: 46px;
  border: none;
  border-radius: 10px;
  font-weight: 650;
  font-size: 14px;
  cursor: pointer;
  touch-action: none;
  color: #fff;
  box-shadow: 0 3px 8px rgba(20, 30, 40, 0.2);
}

.pedal.forward {
  background: #2f7de1;
}

.pedal.reverse {
  background: #e8802a;
}

.pedal.active {
  filter: brightness(0.85);
  transform: translateY(1px);
}

.nudge {
  display: flex;
  gap: 4px;
}

.nudge button,
.wheel-quick button {
  flex: 1;
  border: none;
  border-radius: 6px;
  padding: 4px 6px;
  font-size: 11px;
  background: rgba(255, 255, 255, 0.9);
  color: #26313b;
  cursor: pointer;
}

.wheel-dock {
  position: absolute;
  right: 12px;
  bottom: calc(12px + env(safe-area-inset-bottom, 0px));
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 6px;
}

.wheel-quick {
  display: flex;
  gap: 4px;
  width: 140px;
}

.help {
  position: absolute;
  top: 50px;
  right: 10px;
  max-width: min(420px, calc(100% - 20px));
  max-height: calc(100% - 64px);
  overflow-y: auto;
  z-index: 20;
  background: rgba(255, 255, 255, 0.97);
  border-radius: 10px;
  padding: 12px 16px;
  font-size: 13px;
  box-shadow: 0 8px 24px rgba(20, 30, 40, 0.18);
  cursor: pointer;
}

.help h4 {
  margin: 0 0 6px;
}

.help ul {
  margin: 0 0 6px;
  padding-left: 18px;
  line-height: 1.7;
}

kbd {
  display: inline-block;
  padding: 0 5px;
  border-radius: 4px;
  background: #eef2f5;
  border: 1px solid #cfd8e0;
  font-size: 11px;
  font-family: inherit;
}

.metrics {
  display: grid;
  grid-template-columns: auto auto;
  gap: 4px 10px;
  margin: 0;
  font-size: 12px;
}

.metrics dt {
  color: #5b6773;
}

.metrics dd {
  margin: 0;
  text-align: right;
  font-variant-numeric: tabular-nums;
  font-weight: 600;
}

.c-rear {
  color: #d7323c !important;
}

.c-swing {
  color: #d0701d !important;
}

.c-icr {
  color: #7a3fd0 !important;
}

.layer-list {
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.layer-item {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12px;
  cursor: pointer;
}

.swatch {
  display: inline-block;
  width: 10px;
  height: 10px;
  border-radius: 3px;
  margin-right: 6px;
  vertical-align: -1px;
}

.formula-list {
  list-style: none;
  margin: 0;
  padding: 0;
  display: flex;
  flex-direction: column;
  gap: 6px;
}

.formula-list li {
  display: flex;
  flex-direction: column;
}

.formula-list code {
  font-family: "SF Mono", Menlo, Consolas, monospace;
  font-size: 11.5px;
  color: #24384a;
}

.formula-list span {
  font-size: 11px;
  color: #7b8794;
}

@media (max-width: 1180px) and (min-width: 761px) {
  .vlab-body {
    position: relative;
    grid-template-columns: 280px minmax(0, 1fr);
  }

  .vlab-right-toggle {
    display: inline-flex;
  }

  .vlab-right-backdrop {
    display: block;
    position: fixed;
    inset: 0;
    background: rgba(15, 23, 42, 0.28);
    z-index: 30;
  }

  .vlab-right {
    position: fixed;
    top: var(--vlab-top-height, 56px);
    right: 0;
    bottom: 0;
    width: min(320px, 86vw);
    z-index: 35;
    background: #eef2f5;
    box-shadow: -8px 0 24px rgba(15, 23, 42, 0.16);
    padding-bottom: calc(16px + env(safe-area-inset-bottom, 0px));
    transform: translateX(100%);
    transition: transform 0.2s ease;
    pointer-events: none;
  }

  .vlab-right.is-open {
    transform: translateX(0);
    pointer-events: auto;
  }

  .vlab-right-drawer-bar {
    display: flex;
  }
}

.custom-scene-list {
  display: flex;
  flex-direction: column;
  gap: 4px;
}

.custom-scene-item {
  display: flex;
  align-items: center;
  gap: 4px;
  background: #f5f7fa;
  border-radius: 6px;
  padding: 2px 4px 2px 8px;
}

.custom-scene-load {
  flex: 1;
  border: none;
  background: transparent;
  text-align: left;
  padding: 4px 0;
  font-size: 12px;
  color: #24384a;
  cursor: pointer;
}

.custom-scene-del {
  border: none;
  background: transparent;
  color: #8a96a3;
  cursor: pointer;
  font-size: 15px;
  padding: 2px 6px;
  border-radius: 4px;
}

.custom-scene-del:hover {
  color: #d8342a;
  background: rgba(216, 52, 42, 0.08);
}

.replay-bar {
  position: absolute;
  left: 50%;
  bottom: 14px;
  transform: translateX(-50%);
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 6px 10px;
  border-radius: 10px;
  background: rgba(255, 255, 255, 0.92);
  box-shadow: 0 3px 12px rgba(20, 30, 40, 0.16);
  max-width: calc(100% - 310px);
  min-width: 240px;
}

.replay-slider {
  flex: 1;
  min-width: 100px;
}

.replay-meta {
  font-size: 11px;
  color: #4b5a68;
  font-variant-numeric: tabular-nums;
  white-space: nowrap;
}

.replay-btn,
.replay-resume {
  border: none;
  border-radius: 6px;
  padding: 4px 8px;
  font-size: 12px;
  cursor: pointer;
  white-space: nowrap;
}

.replay-btn {
  background: #eef2f5;
  color: #26313b;
}

.replay-resume {
  background: #2f7de1;
  color: #fff;
  font-weight: 600;
}

@media (max-width: 760px) {
  .vlab {
    height: 100dvh;
    overflow-y: auto;
    -webkit-overflow-scrolling: touch;
    padding-bottom: env(safe-area-inset-bottom, 0px);
  }

  .vlab-home {
    width: 36px;
    height: 36px;
  }

  .vlab-body {
    display: flex;
    flex-direction: column;
    flex: none;
  }

  .vlab-stage {
    order: -1;
    height: 68dvh;
    min-height: 380px;
    flex: none;
  }

  .vlab-right {
    display: flex;
  }

  .vlab-mode {
    width: 100%;
    order: 10;
  }

  .vlab-panel {
    overflow: visible;
  }

  .hud {
    top: 8px;
    left: 8px;
    gap: 6px;
    padding: 5px 8px;
    font-size: 11px;
    flex-wrap: wrap;
    max-width: calc(100% - 168px);
    z-index: 4;
  }

  .view-tools {
    top: 8px;
    right: 8px;
    z-index: 4;
  }

  .replay-bar {
    bottom: auto;
    top: 64px;
    max-width: calc(100% - 16px);
    min-width: 0;
    width: calc(100% - 16px);
    z-index: 5;
  }

  .toast {
    top: 68px;
    font-size: 12px;
    padding: 6px 12px;
  }

  .toast.with-replay {
    top: 112px;
  }

  .nudge button,
  .wheel-quick button,
  .replay-btn,
  .replay-resume {
    min-height: 34px;
    padding: 6px 8px;
    font-size: 12px;
  }

  .custom-scene-del {
    min-width: 34px;
    min-height: 34px;
  }
}

@media (display-mode: standalone) {
  .vlab {
    padding-top: var(--vlab-top-height, calc(52px + env(safe-area-inset-top, 0px)));
    box-sizing: border-box;
  }

  .vlab-top {
    position: fixed;
    top: 0;
    left: 0;
    right: 0;
    z-index: 42;
    background: #ffffff;
    backdrop-filter: none;
    -webkit-backdrop-filter: none;
  }
}

:global(html.is-pwa-standalone) .vlab {
  padding-top: var(--vlab-top-height, calc(52px + env(safe-area-inset-top, 0px)));
  box-sizing: border-box;
}

:global(html.is-pwa-standalone) .vlab-top {
  position: fixed;
  top: 0;
  left: 0;
  right: 0;
  z-index: 42;
  background: #ffffff;
  backdrop-filter: none;
  -webkit-backdrop-filter: none;
}
</style>
