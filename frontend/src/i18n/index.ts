import { computed, ref, watch } from "vue";
import {
  dateDeDE,
  dateEnUS,
  dateFrFR,
  dateJaJP,
  dateKoKR,
  dateZhCN,
  deDE,
  enUS,
  frFR,
  jaJP,
  koKR,
  zhCN,
  type NDateLocale,
  type NLocale,
} from "naive-ui";
import { curatedEnglishMessages } from "./english.overrides";
import {
  curatedFrenchMessages,
  curatedGermanMessages,
  curatedJapaneseMessages,
  curatedKoreanMessages,
} from "./localeOverrides";

export type AppLocale = "zh-CN" | "en-US" | "de-DE" | "fr-FR" | "ja-JP" | "ko-KR";

export interface LocaleOption {
  value: AppLocale;
  label: string;
  shortLabel: string;
  drawioLang: string;
}

export const appLocaleOptions: LocaleOption[] = [
  { value: "zh-CN", label: "简体中文", shortLabel: "中文", drawioLang: "zh" },
  { value: "en-US", label: "English", shortLabel: "EN", drawioLang: "en" },
  { value: "de-DE", label: "Deutsch", shortLabel: "DE", drawioLang: "de" },
  { value: "fr-FR", label: "Français", shortLabel: "FR", drawioLang: "fr" },
  { value: "ja-JP", label: "日本語", shortLabel: "JA", drawioLang: "ja" },
  { value: "ko-KR", label: "한국어", shortLabel: "KO", drawioLang: "ko" },
];

const SUPPORTED_LOCALES = new Set<AppLocale>(appLocaleOptions.map((item) => item.value));
const STORAGE_KEY = "space-station:locale";
const translatedAttributes = ["aria-label", "aria-description", "alt", "placeholder", "title"] as const;

interface NodeTranslationState {
  source: string;
  translated: string;
  locale: AppLocale;
}

interface LoadedDictionary {
  messages: Record<string, string>;
  replacements: Array<[string, string]>;
}

const textState = new WeakMap<Text, NodeTranslationState>();
const attributeState = new WeakMap<Element, Map<string, NodeTranslationState>>();
const dictionaryCache = new Map<AppLocale, LoadedDictionary>();
const dictionaryPromises = new Map<AppLocale, Promise<LoadedDictionary>>();

function initialLocale(): AppLocale {
  const stored = localStorage.getItem(STORAGE_KEY) as AppLocale | null;
  if (stored && SUPPORTED_LOCALES.has(stored)) return stored;
  const nav = (navigator.language || "").toLowerCase();
  if (nav.startsWith("zh")) return "zh-CN";
  if (nav.startsWith("de")) return "de-DE";
  if (nav.startsWith("fr")) return "fr-FR";
  if (nav.startsWith("ja")) return "ja-JP";
  if (nav.startsWith("ko")) return "ko-KR";
  return "en-US";
}

export const appLocale = ref<AppLocale>(initialLocale());
export const currentLocaleOption = computed(
  () => appLocaleOptions.find((item) => item.value === appLocale.value) ?? appLocaleOptions[0],
);

const naiveLocales: Record<AppLocale, NLocale> = {
  "zh-CN": zhCN,
  "en-US": enUS,
  "de-DE": deDE,
  "fr-FR": frFR,
  "ja-JP": jaJP,
  "ko-KR": koKR,
};

const naiveDateLocales: Record<AppLocale, NDateLocale> = {
  "zh-CN": dateZhCN,
  "en-US": dateEnUS,
  "de-DE": dateDeDE,
  "fr-FR": dateFrFR,
  "ja-JP": dateJaJP,
  "ko-KR": dateKoKR,
};

export const naiveLocale = computed(() => naiveLocales[appLocale.value]);
export const naiveDateLocale = computed(() => naiveDateLocales[appLocale.value]);

function buildLoadedDictionary(generated: Record<string, string>, curated: Record<string, string>): LoadedDictionary {
  const messages = { ...generated, ...curated };
  const replacements = Object.entries(messages)
    .filter(([source, translated]) => (source.match(/\p{Script=Han}/gu)?.length ?? 0) >= 3 && source !== translated)
    .sort(([left], [right]) => right.length - left.length);
  return { messages, replacements };
}

async function loadLocaleDictionary(locale: AppLocale): Promise<LoadedDictionary | null> {
  if (locale === "zh-CN") return null;
  const cached = dictionaryCache.get(locale);
  if (cached) return cached;
  let promise = dictionaryPromises.get(locale);
  if (!promise) {
    promise = (async () => {
      let loaded: LoadedDictionary;
      if (locale === "en-US") {
        const mod = await import("./english.generated");
        loaded = buildLoadedDictionary(mod.englishMessages, curatedEnglishMessages);
      } else if (locale === "de-DE") {
        const mod = await import("./german.generated");
        loaded = buildLoadedDictionary(mod.germanMessages, curatedGermanMessages);
      } else if (locale === "fr-FR") {
        const mod = await import("./french.generated");
        loaded = buildLoadedDictionary(mod.frenchMessages, curatedFrenchMessages);
      } else if (locale === "ja-JP") {
        const mod = await import("./japanese.generated");
        loaded = buildLoadedDictionary(mod.japaneseMessages, curatedJapaneseMessages);
      } else {
        const mod = await import("./korean.generated");
        loaded = buildLoadedDictionary(mod.koreanMessages, curatedKoreanMessages);
      }
      dictionaryCache.set(locale, loaded);
      return loaded;
    })();
    dictionaryPromises.set(locale, promise);
  }
  return promise;
}

function preserveOuterWhitespace(source: string, translated: string) {
  const leading = source.match(/^\s*/)?.[0] ?? "";
  const trailing = source.match(/\s*$/)?.[0] ?? "";
  return `${leading}${translated}${trailing}`;
}

interface DynamicLocaleTemplates {
  addFavorite: (name: string) => string;
  removeFavorite: (name: string) => string;
  recentCount: (n: string) => string;
  weeklyReplacements: (n: string) => string;
  weekdaysShort: Record<string, string>;
  weekdaysFull: Record<string, string>;
  months: string[];
  formatDate: (month: number, day: number, weekdayKey: string) => string;
  targetLabel: string;
  networkLabel: string;
  copyLabel: string;
  moveLabel: string;
  leftLabel: string;
  rightLabel: string;
  filterLabel: (name: string) => string;
  availableSize: (size: string) => string;
  diffCounts: Record<string, string>;
  totalLines: (n: string) => string;
  lineNumberRange: (n: string) => string;
  selectLine: (n: string, withHint: boolean) => string;
  characterCount: (n: string) => string;
  digitCount: (n: string) => string;
  searchResults: (n: string) => string;
  accountCount: (n: string) => string;
  docCount: (n: string) => string;
  reachablePct: (n: string) => string;
  exportedBoard: (name: string) => string;
  exportedAllBoards: (n: string) => string;
  importedBoards: (overwrite: boolean, n: string) => string;
  overwriteBoard: (name: string) => string;
  singleBoardSummary: (name: string, tasks: string, tags: string) => string;
  fullBackupSummary: (boards: string, tasks: string, tags: string, filters: string) => string;
  oneDomainPerLine: string;
  oneIpPerLine: string;
  itemsSuffix: string;
  timesSuffix: string;
  daysSuffix: string;
  description: string;
  dropToPane: string;
  dropImage: string;
}

const dynamicTemplates: Record<Exclude<AppLocale, "zh-CN">, DynamicLocaleTemplates> = {
  "en-US": {
    addFavorite: (name) => `Add ${name} to favorites`,
    removeFavorite: (name) => `Remove ${name} from favorites`,
    recentCount: (n) => `${n} recent`,
    weeklyReplacements: (n) => `Happening this week · ${n} substitutions`,
    weekdaysShort: { 一: "Mon", 二: "Tue", 三: "Wed", 四: "Thu", 五: "Fri", 六: "Sat", 日: "Sun" },
    weekdaysFull: { 一: "Monday", 二: "Tuesday", 三: "Wednesday", 四: "Thursday", 五: "Friday", 六: "Saturday", 日: "Sunday" },
    months: ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"],
    formatDate: (m, d, w) => `${dynamicTemplates["en-US"].weekdaysFull[w]}, ${dynamicTemplates["en-US"].months[m - 1]} ${d}`,
    targetLabel: "Targets",
    networkLabel: "Network",
    copyLabel: "Copy",
    moveLabel: "Move",
    leftLabel: "Left",
    rightLabel: "Right",
    filterLabel: (name) => `Filter ${name}`,
    availableSize: (size) => `${size} available`,
    diffCounts: { 不同: "Different", 仅左: "Left only", 仅右: "Right only", 相同: "Same" },
    totalLines: (n) => `${n} lines total`,
    lineNumberRange: (n) => `Enter a line number from 1 to ${n}`,
    selectLine: (n, hint) => `Select line ${n}${hint ? "; drag or Shift-click to select multiple lines" : ""}`,
    characterCount: (n) => `${n} characters`,
    digitCount: (n) => `${n} digits`,
    searchResults: (n) => `Search results (${n})`,
    accountCount: (n) => `${n} accounts`,
    docCount: (n) => `${n} docs`,
    reachablePct: (n) => `${n}% reachable`,
    exportedBoard: (name) => `Exported plan "${name}"`,
    exportedAllBoards: (n) => `Exported all ${n} plans`,
    importedBoards: (ow, n) => `${ow ? "Overwrote with" : "Imported"} ${n} plans`,
    overwriteBoard: (name) => `Overwrite current plan "${name}"`,
    singleBoardSummary: (name, tasks, tags) => `Single plan file: "${name}" (${tasks} tasks, ${tags} tags).`,
    fullBackupSummary: (b, t, g, f) => `Full backup: ${b} plans, ${t} tasks, ${g} tags, ${f} filters.`,
    oneDomainPerLine: "One domain per line",
    oneIpPerLine: "One IP address per line",
    itemsSuffix: "$1 items",
    timesSuffix: "$1 times",
    daysSuffix: "$1 days",
    description: "Space Station lightweight utility bay",
    dropToPane: '"Drop into this pane"',
    dropImage: '"Drop images here to upload & insert"',
  },
  "de-DE": {
    addFavorite: (name) => `${name} zu Favoriten hinzufügen`,
    removeFavorite: (name) => `${name} aus Favoriten entfernen`,
    recentCount: (n) => `${n} zuletzt`,
    weeklyReplacements: (n) => `Diese Woche · ${n} Ersetzungen`,
    weekdaysShort: { 一: "Mo", 二: "Di", 三: "Mi", 四: "Do", 五: "Fr", 六: "Sa", 日: "So" },
    weekdaysFull: { 一: "Montag", 二: "Dienstag", 三: "Mittwoch", 四: "Donnerstag", 五: "Freitag", 六: "Samstag", 日: "Sonntag" },
    months: ["Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August", "September", "Oktober", "November", "Dezember"],
    formatDate: (m, d, w) => `${dynamicTemplates["de-DE"].weekdaysFull[w]}, ${d}. ${dynamicTemplates["de-DE"].months[m - 1]}`,
    targetLabel: "Ziele",
    networkLabel: "Netzwerk",
    copyLabel: "Kopieren",
    moveLabel: "Verschieben",
    leftLabel: "Links",
    rightLabel: "Rechts",
    filterLabel: (name) => `${name} filtern`,
    availableSize: (size) => `${size} verfügbar`,
    diffCounts: { 不同: "Unterschiedlich", 仅左: "Nur links", 仅右: "Nur rechts", 相同: "Identisch" },
    totalLines: (n) => `${n} Zeilen gesamt`,
    lineNumberRange: (n) => `Zeilennummer von 1 bis ${n} eingeben`,
    selectLine: (n, hint) => `Zeile ${n} auswählen${hint ? "; ziehen oder Umschalt+Klick für mehrere Zeilen" : ""}`,
    characterCount: (n) => `${n} Zeichen`,
    digitCount: (n) => `${n} Stellen`,
    searchResults: (n) => `Suchergebnisse (${n})`,
    accountCount: (n) => `${n} Konten`,
    docCount: (n) => `${n} Dokumente`,
    reachablePct: (n) => `${n}% erreichbar`,
    exportedBoard: (name) => `Plan „${name}“ exportiert`,
    exportedAllBoards: (n) => `Alle ${n} Pläne exportiert`,
    importedBoards: (ow, n) => `${n} Pläne ${ow ? "überschrieben" : "importiert"}`,
    overwriteBoard: (name) => `Aktuellen Plan „${name}“ überschreiben`,
    singleBoardSummary: (name, tasks, tags) => `Einzelplan: „${name}“ (${tasks} Aufgaben, ${tags} Tags).`,
    fullBackupSummary: (b, t, g, f) => `Voll-Backup: ${b} Pläne, ${t} Aufgaben, ${g} Tags, ${f} Filter.`,
    oneDomainPerLine: "Eine Domain pro Zeile",
    oneIpPerLine: "Eine IP-Adresse pro Zeile",
    itemsSuffix: "$1 Einträge",
    timesSuffix: "$1 Mal",
    daysSuffix: "$1 Tage",
    description: "Space Station leichtgewichtige Werkzeugbox",
    dropToPane: '"In diesen Bereich ziehen"',
    dropImage: '"Bilder ablegen zum Hochladen & Einfügen"',
  },
  "fr-FR": {
    addFavorite: (name) => `Ajouter ${name} aux favoris`,
    removeFavorite: (name) => `Retirer ${name} des favoris`,
    recentCount: (n) => `${n} récents`,
    weeklyReplacements: (n) => `Cette semaine · ${n} substitutions`,
    weekdaysShort: { 一: "Lun", 二: "Mar", 三: "Mer", 四: "Jeu", 五: "Ven", 六: "Sam", 日: "Dim" },
    weekdaysFull: { 一: "Lundi", 二: "Mardi", 三: "Mercredi", 四: "Jeudi", 五: "Vendredi", 六: "Samedi", 日: "Dimanche" },
    months: ["janvier", "février", "mars", "avril", "mai", "juin", "juillet", "août", "septembre", "octobre", "novembre", "décembre"],
    formatDate: (m, d, w) => `${dynamicTemplates["fr-FR"].weekdaysFull[w]} ${d} ${dynamicTemplates["fr-FR"].months[m - 1]}`,
    targetLabel: "Cibles",
    networkLabel: "Réseau",
    copyLabel: "Copier",
    moveLabel: "Déplacer",
    leftLabel: "Gauche",
    rightLabel: "Droite",
    filterLabel: (name) => `Filtrer ${name}`,
    availableSize: (size) => `${size} disponibles`,
    diffCounts: { 不同: "Différents", 仅左: "Gauche seul.", 仅右: "Droite seul.", 相同: "Identiques" },
    totalLines: (n) => `${n} lignes au total`,
    lineNumberRange: (n) => `Entrez un numéro de ligne de 1 à ${n}`,
    selectLine: (n, hint) => `Sélectionner la ligne ${n}${hint ? " ; glisser ou Maj+clic pour plusieurs lignes" : ""}`,
    characterCount: (n) => `${n} caractères`,
    digitCount: (n) => `${n} chiffres`,
    searchResults: (n) => `Résultats (${n})`,
    accountCount: (n) => `${n} comptes`,
    docCount: (n) => `${n} documents`,
    reachablePct: (n) => `${n}% joignables`,
    exportedBoard: (name) => `Plan « ${name} » exporté`,
    exportedAllBoards: (n) => `Tous les ${n} plans exportés`,
    importedBoards: (ow, n) => `${n} plans ${ow ? "remplacés" : "importés"}`,
    overwriteBoard: (name) => `Remplacer le plan actuel « ${name} »`,
    singleBoardSummary: (name, tasks, tags) => `Plan unique : « ${name} » (${tasks} tâches, ${tags} étiquettes).`,
    fullBackupSummary: (b, t, g, f) => `Sauvegarde complète : ${b} plans, ${t} tâches, ${g} étiquettes, ${f} filtres.`,
    oneDomainPerLine: "Un domaine par ligne",
    oneIpPerLine: "Une adresse IP par ligne",
    itemsSuffix: "$1 éléments",
    timesSuffix: "$1 fois",
    daysSuffix: "$1 jours",
    description: "Space Station boîte à outils légère",
    dropToPane: '"Déposer dans ce volet"',
    dropImage: '"Déposez les images pour les insérer"',
  },
  "ja-JP": {
    addFavorite: (name) => `${name}をお気に入りに追加`,
    removeFavorite: (name) => `${name}をお気に入りから削除`,
    recentCount: (n) => `最近 ${n} 件`,
    weeklyReplacements: (n) => `今週発生 · ${n} 回代替`,
    weekdaysShort: { 一: "月", 二: "火", 三: "水", 四: "木", 五: "金", 六: "土", 日: "日" },
    weekdaysFull: { 一: "月曜日", 二: "火曜日", 三: "水曜日", 四: "木曜日", 五: "金曜日", 六: "土曜日", 日: "日曜日" },
    months: ["1月", "2月", "3月", "4月", "5月", "6月", "7月", "8月", "9月", "10月", "11月", "12月"],
    formatDate: (m, d, w) => `${m}月${d}日 (${dynamicTemplates["ja-JP"].weekdaysShort[w]})`,
    targetLabel: "対象",
    networkLabel: "ネットワーク",
    copyLabel: "コピー",
    moveLabel: "移動",
    leftLabel: "左",
    rightLabel: "右",
    filterLabel: (name) => `${name} を絞り込み`,
    availableSize: (size) => `空き ${size}`,
    diffCounts: { 不同: "差異", 仅左: "左のみ", 仅右: "右のみ", 相同: "一致" },
    totalLines: (n) => `全 ${n} 行`,
    lineNumberRange: (n) => `1 から ${n} の行番号を入力してください`,
    selectLine: (n, hint) => `${n} 行目を選択${hint ? "（ドラッグまたは Shift+クリックで複数選択）" : ""}`,
    characterCount: (n) => `${n} 文字`,
    digitCount: (n) => `${n} 桁`,
    searchResults: (n) => `検索結果 (${n})`,
    accountCount: (n) => `${n} 件のアカウント`,
    docCount: (n) => `${n} 件の文書`,
    reachablePct: (n) => `${n}% 到達可能`,
    exportedBoard: (name) => `プラン「${name}」をエクスポートしました`,
    exportedAllBoards: (n) => `全 ${n} 件のプランをエクスポートしました`,
    importedBoards: (ow, n) => `${n} 件のプランを${ow ? "上書きインポート" : "インポート"}しました`,
    overwriteBoard: (name) => `現在のプラン「${name}」を上書き`,
    singleBoardSummary: (name, tasks, tags) => `単一プラン：「${name}」（タスク ${tasks} 件、タグ ${tags} 件）。`,
    fullBackupSummary: (b, t, g, f) => `完全バックアップ：プラン ${b} 件、タスク ${t} 件、タグ ${g} 件、フィルター ${f} 件。`,
    oneDomainPerLine: "1行に1つのドメイン",
    oneIpPerLine: "1行に1つの IP アドレス",
    itemsSuffix: "$1 件",
    timesSuffix: "$1 回",
    daysSuffix: "$1 日",
    description: "Space Station 軽量ツールベイ",
    dropToPane: '"このペインにドロップ"',
    dropImage: '"ドロップして画像を挿入"',
  },
  "ko-KR": {
    addFavorite: (name) => `${name}을(를) 즐겨찾기에 추가`,
    removeFavorite: (name) => `${name}을(를) 즐겨찾기에서 제거`,
    recentCount: (n) => `최근 ${n}개`,
    weeklyReplacements: (n) => `이번 주 발생 · ${n}회 대체`,
    weekdaysShort: { 一: "월", 二: "화", 三: "수", 四: "목", 五: "금", 六: "토", 日: "일" },
    weekdaysFull: { 一: "월요일", 二: "화요일", 三: "수요일", 四: "목요일", 五: "금요일", 六: "토요일", 日: "일요일" },
    months: ["1월", "2월", "3월", "4월", "5월", "6월", "7월", "8월", "9월", "10월", "11월", "12월"],
    formatDate: (m, d, w) => `${m}월 ${d}일 ${dynamicTemplates["ko-KR"].weekdaysFull[w]}`,
    targetLabel: "대상",
    networkLabel: "네트워크",
    copyLabel: "복사",
    moveLabel: "이동",
    leftLabel: "왼쪽",
    rightLabel: "오른쪽",
    filterLabel: (name) => `${name} 필터`,
    availableSize: (size) => `${size} 사용 가능`,
    diffCounts: { 不同: "다름", 仅左: "왼쪽만", 仅右: "오른쪽만", 相同: "같음" },
    totalLines: (n) => `총 ${n}줄`,
    lineNumberRange: (n) => `1부터 ${n} 사이의 줄 번호를 입력하세요`,
    selectLine: (n, hint) => `${n}번째 줄 선택${hint ? " (드래그 또는 Shift+클릭으로 여러 줄 선택)" : ""}`,
    characterCount: (n) => `${n}자`,
    digitCount: (n) => `${n}자리`,
    searchResults: (n) => `검색 결과 (${n})`,
    accountCount: (n) => `계정 ${n}개`,
    docCount: (n) => `문서 ${n}개`,
    reachablePct: (n) => `${n}% 연결 가능`,
    exportedBoard: (name) => `계획표 "${name}"을(를) 내보냈습니다`,
    exportedAllBoards: (n) => `전체 계획표 ${n}개를 내보냈습니다`,
    importedBoards: (ow, n) => `계획표 ${n}개를 ${ow ? "덮어쓰기 완료" : "가져왔습니다"}`,
    overwriteBoard: (name) => `현재 계획표 "${name}" 덮어쓰기`,
    singleBoardSummary: (name, tasks, tags) => `단일 계획표: "${name}" (작업 ${tasks}개, 태그 ${tags}개).`,
    fullBackupSummary: (b, t, g, f) => `전체 백업: 계획표 ${b}개, 작업 ${t}개, 태그 ${g}개, 필터 ${f}개.`,
    oneDomainPerLine: "한 줄에 하나의 도메인",
    oneIpPerLine: "한 줄에 하나의 IP 주소",
    itemsSuffix: "$1개",
    timesSuffix: "$1회",
    daysSuffix: "$1일",
    description: "Space Station 경량 도구함",
    dropToPane: '"이 창으로 드롭"',
    dropImage: '"이미지를 놓아 업로드 및 삽입"',
  },
};

export function translateText(source: string): string {
  const locale = appLocale.value;
  if (locale === "zh-CN" || !/\p{Script=Han}/u.test(source)) return source;
  const dict = dictionaryCache.get(locale);
  const messages = dict?.messages ?? {};
  const tpl = dynamicTemplates[locale];

  const trimmed = source.trim();
  const exact = messages[trimmed];
  if (exact) return preserveOuterWhitespace(source, exact);

  const addFavorite = trimmed.match(/^将(.+)加入喜爱$/u);
  if (addFavorite) return preserveOuterWhitespace(source, tpl.addFavorite(messages[addFavorite[1]] ?? addFavorite[1]));
  const removeFavorite = trimmed.match(/^从喜爱中移除(.+)$/u);
  if (removeFavorite) return preserveOuterWhitespace(source, tpl.removeFavorite(messages[removeFavorite[1]] ?? removeFavorite[1]));
  const recentCount = trimmed.match(/^最近\s*(\d+)\s*个$/u);
  if (recentCount) return preserveOuterWhitespace(source, tpl.recentCount(recentCount[1]));
  const weeklyReplacements = trimmed.match(/^本周发生\s*·\s*(\d+)\s*次替代$/u);
  if (weeklyReplacements) return preserveOuterWhitespace(source, tpl.weeklyReplacements(weeklyReplacements[1]));
  if (/^周[一二三四五六日](、周[一二三四五六日])*$/u.test(trimmed)) {
    return preserveOuterWhitespace(source, trimmed.split("、").map((day) => tpl.weekdaysShort[day.at(-1) ?? ""] ?? day).join(", "));
  }
  const pluginMeta = trimmed.match(/^(目标|网络)：(.*)$/u);
  if (pluginMeta) return preserveOuterWhitespace(source, `${pluginMeta[1] === "目标" ? tpl.targetLabel : tpl.networkLabel}: ${messages[pluginMeta[2]] ?? pluginMeta[2]}`);
  const transferAction = trimmed.match(/^(复制|移动)\s*([←→])$/u);
  if (transferAction) return preserveOuterWhitespace(source, `${transferAction[1] === "复制" ? tpl.copyLabel : tpl.moveLabel} ${transferAction[2]}`);
  const paneLabel = trimmed.match(/^(左侧|右侧)\s*·\s*(.+)$/u);
  if (paneLabel) return preserveOuterWhitespace(source, `${paneLabel[1] === "左侧" ? tpl.leftLabel : tpl.rightLabel} · ${paneLabel[2]}`);
  const filterLabel = trimmed.match(/^筛选\s+(.+)$/u);
  if (filterLabel) return preserveOuterWhitespace(source, tpl.filterLabel(filterLabel[1]));
  const availableSize = trimmed.match(/^([\d.,]+\s*[A-Za-z]+)\s+可用$/u);
  if (availableSize) return preserveOuterWhitespace(source, tpl.availableSize(availableSize[1]));
  const simpleCount = trimmed.match(/^(不同|仅左|仅右|相同)\s+(\d+)$/u);
  if (simpleCount) return preserveOuterWhitespace(source, `${tpl.diffCounts[simpleCount[1]] ?? simpleCount[1]} ${simpleCount[2]}`);
  const totalLines = trimmed.match(/^共\s*(\d+)\s*行$/u);
  if (totalLines) return preserveOuterWhitespace(source, tpl.totalLines(totalLines[1]));
  const lineNumberRange = trimmed.match(/^请输入\s*1\s*到\s*(\d+)\s*之间的行号$/u);
  if (lineNumberRange) return preserveOuterWhitespace(source, tpl.lineNumberRange(lineNumberRange[1]));
  const selectLine = trimmed.match(/^选择第\s*(\d+)\s*行(?:；拖动或 Shift\+单击选择多行)?$/u);
  if (selectLine) return preserveOuterWhitespace(source, tpl.selectLine(selectLine[1], trimmed.includes("拖动")));
  const characterCount = trimmed.match(/^([\d,.]+)\s*字符$/u);
  if (characterCount) return preserveOuterWhitespace(source, tpl.characterCount(characterCount[1]));
  const digitCount = trimmed.match(/^(6|8)\s*位$/u);
  if (digitCount) return preserveOuterWhitespace(source, tpl.digitCount(digitCount[1]));
  const searchResultCount = trimmed.match(/^搜索结果\s*\((\d+)\)$/u);
  if (searchResultCount) return preserveOuterWhitespace(source, tpl.searchResults(searchResultCount[1]));
  const accountCount = trimmed.match(/^(\d+)\s*个账号$/u);
  if (accountCount) return preserveOuterWhitespace(source, tpl.accountCount(accountCount[1]));
  const docCount = trimmed.match(/^(\d+)\s*篇文档$/u);
  if (docCount) return preserveOuterWhitespace(source, tpl.docCount(docCount[1]));
  const genericCount = trimmed.match(/^(\d+)\s*个$/u);
  if (genericCount) return preserveOuterWhitespace(source, genericCount[1]);
  const reachablePct = trimmed.match(/^(\d+(?:\.\d+)?)%\s*可达$/u);
  if (reachablePct) return preserveOuterWhitespace(source, tpl.reachablePct(reachablePct[1]));
  const exportedBoard = trimmed.match(/^已导出计划表「(.+)」$/u);
  if (exportedBoard) return preserveOuterWhitespace(source, tpl.exportedBoard(exportedBoard[1]));
  const exportedAllBoards = trimmed.match(/^已导出全部\s*(\d+)\s*个计划表$/u);
  if (exportedAllBoards) return preserveOuterWhitespace(source, tpl.exportedAllBoards(exportedAllBoards[1]));
  const importedBoards = trimmed.match(/^已(覆盖|追加)导入\s*(\d+)\s*个计划表$/u);
  if (importedBoards) return preserveOuterWhitespace(source, tpl.importedBoards(importedBoards[1] === "覆盖", importedBoards[2]));
  const overwriteBoardLabel = trimmed.match(/^覆盖当前计划表「(.+)」(?:的全部任务)?$/u);
  if (overwriteBoardLabel) return preserveOuterWhitespace(source, tpl.overwriteBoard(overwriteBoardLabel[1]));
  const singleBoardSummary = trimmed.match(/^单表文件：计划表「(.+)」，共\s*(\d+)\s*项任务、(\d+)\s*个标签。$/u);
  if (singleBoardSummary) {
    return preserveOuterWhitespace(source, tpl.singleBoardSummary(singleBoardSummary[1], singleBoardSummary[2], singleBoardSummary[3]));
  }
  const fullBackupSummary = trimmed.match(/^全量备份：共\s*(\d+)\s*个计划表、(\d+)\s*项任务、(\d+)\s*个标签、(\d+)\s*个过滤器。$/u);
  if (fullBackupSummary) {
    return preserveOuterWhitespace(source, tpl.fullBackupSummary(fullBackupSummary[1], fullBackupSummary[2], fullBackupSummary[3], fullBackupSummary[4]));
  }
  const date = trimmed.match(/^(\d{1,2})月(\d{1,2})日星期([一二三四五六日])$/u);
  if (date) {
    return preserveOuterWhitespace(source, tpl.formatDate(Number(date[1]), Number(date[2]), date[3]));
  }

  let translated = source;
  translated = translated
    .replace(/每行一个域名/gu, tpl.oneDomainPerLine)
    .replace(/每行一个\s*IP/gu, tpl.oneIpPerLine)
    .replace(/(\d+)\s*项/gu, tpl.itemsSuffix)
    .replace(/(\d+)\s*次/gu, tpl.timesSuffix)
    .replace(/(\d+)\s*天/gu, tpl.daysSuffix);
  if (dict) {
    for (const [chinese, target] of dict.replacements) {
      if (translated.includes(chinese)) translated = translated.split(chinese).join(target);
    }
  }
  return translated;
}

function isInsideIgnoredElement(node: Node | null): boolean {
  let current: Node | null = node;
  while (current) {
    if (current.nodeType === Node.ELEMENT_NODE && (current as Element).hasAttribute("data-i18n-ignore")) {
      return true;
    }
    current = current.parentNode;
  }
  return false;
}

function translateTextNode(node: Text) {
  if (isInsideIgnoredElement(node.parentNode)) return;
  const state = textState.get(node);
  const targetLocale = appLocale.value;

  // Resolve canonical Chinese source when switching between non-Chinese locales (including Japanese Kanji).
  const source = state && node.data === state.translated ? state.source : node.data;

  if (targetLocale === "zh-CN") {
    if (state && node.data === state.translated) node.data = state.source;
    textState.delete(node);
    return;
  }

  if (state && node.data === state.translated && state.locale === targetLocale) return;

  const translated = translateText(source);
  if (translated === node.data) {
    if (source !== translated) {
      textState.set(node, { source, translated, locale: targetLocale });
    }
    return;
  }
  textState.set(node, { source, translated, locale: targetLocale });
  node.data = translated;
}

function translateElementAttributes(element: Element) {
  if (isInsideIgnoredElement(element)) return;
  let states = attributeState.get(element);
  const targetLocale = appLocale.value;
  for (const name of translatedAttributes) {
    if (!element.hasAttribute(name)) continue;
    const value = element.getAttribute(name) ?? "";
    const state = states?.get(name);
    const source = state && value === state.translated ? state.source : value;

    if (targetLocale === "zh-CN") {
      if (state && value === state.translated) element.setAttribute(name, state.source);
      states?.delete(name);
      continue;
    }

    if (state && value === state.translated && state.locale === targetLocale) continue;

    const translated = translateText(source);
    if (translated === value) {
      if (source !== translated) {
        if (!states) {
          states = new Map();
          attributeState.set(element, states);
        }
        states.set(name, { source, translated, locale: targetLocale });
      }
      continue;
    }
    if (!states) {
      states = new Map();
      attributeState.set(element, states);
    }
    states.set(name, { source, translated, locale: targetLocale });
    element.setAttribute(name, translated);
  }
}

function translateTree(root: Node) {
  if (root.nodeType === Node.TEXT_NODE) {
    translateTextNode(root as Text);
    return;
  }
  if (root.nodeType !== Node.ELEMENT_NODE && root.nodeType !== Node.DOCUMENT_FRAGMENT_NODE) return;
  if (root.nodeType === Node.ELEMENT_NODE) {
    if ((root as Element).hasAttribute("data-i18n-ignore")) return;
    translateElementAttributes(root as Element);
  }
  const walker = document.createTreeWalker(root, NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT);
  let current: Node | null;
  while ((current = walker.nextNode())) {
    if (current.nodeType === Node.TEXT_NODE) translateTextNode(current as Text);
    else translateElementAttributes(current as Element);
  }
}

function updateDocumentMetadata() {
  const locale = appLocale.value;
  document.documentElement.lang = locale;
  const tpl = locale === "zh-CN" ? null : dynamicTemplates[locale];
  document.querySelector('meta[name="description"]')?.setAttribute(
    "content",
    tpl ? tpl.description : "Space Station 轻量工具舱",
  );
  document.documentElement.style.setProperty(
    "--i18n-drop-to-pane",
    tpl ? tpl.dropToPane : '"拖放到此分屏"',
  );
  document.documentElement.style.setProperty(
    "--i18n-drop-image",
    tpl ? tpl.dropImage : '"松开即可上传并插入图片"',
  );
}

let observer: MutationObserver | undefined;
let applySequence = 0;

async function applyLocale(locale: AppLocale) {
  const seq = ++applySequence;
  updateDocumentMetadata();
  if (locale !== "zh-CN") {
    await loadLocaleDictionary(locale);
    if (seq !== applySequence) return;
  }
  if (document.body) translateTree(document.body);
}

export function installI18n() {
  observer?.disconnect();
  observer = new MutationObserver((mutations) => {
    for (const mutation of mutations) {
      if (mutation.type === "childList") mutation.addedNodes.forEach(translateTree);
      else if (mutation.type === "characterData") translateTextNode(mutation.target as Text);
      else if (mutation.type === "attributes") translateElementAttributes(mutation.target as Element);
    }
  });
  observer.observe(document.body, {
    attributes: true,
    attributeFilter: [...translatedAttributes],
    childList: true,
    characterData: true,
    subtree: true,
  });
  void applyLocale(appLocale.value);
}

export function setAppLocale(locale: AppLocale) {
  if (!SUPPORTED_LOCALES.has(locale)) return;
  appLocale.value = locale;
}

export function toggleAppLocale() {
  const index = appLocaleOptions.findIndex((item) => item.value === appLocale.value);
  const next = appLocaleOptions[(index + 1) % appLocaleOptions.length];
  setAppLocale(next.value);
}

watch(appLocale, (locale) => {
  localStorage.setItem(STORAGE_KEY, locale);
  void applyLocale(locale);
});
