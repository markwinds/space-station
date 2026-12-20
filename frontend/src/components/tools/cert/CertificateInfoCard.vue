<template>
  <article class="cert-info-card">
    <header class="cert-card-head">
      <div class="cert-card-title">
        <strong>{{ title || cert.subject.commonName || cert.subject.raw || "X.509 证书" }}</strong>
        <div class="cert-badges">
          <span v-if="badge" class="cert-pill neutral">{{ badge }}</span>
          <span class="cert-pill" :class="statusClass">{{ statusText }}</span>
          <span v-if="cert.isCa" class="cert-pill purple">CA</span>
          <span v-if="cert.selfSigned" class="cert-pill neutral">自签名</span>
          <span class="cert-pill neutral">{{ cert.publicKeyAlgorithm }} {{ cert.publicKeyBits ? `${cert.publicKeyBits}b` : "" }}</span>
        </div>
      </div>
      <div v-if="cert.pem" class="cert-card-actions">
        <button type="button" class="cert-mini-btn" @click="copyText(cert.pem!, '证书 PEM 已复制')">复制 PEM</button>
        <button type="button" class="cert-mini-btn" @click="downloadPem">下载</button>
      </div>
    </header>

    <div class="cert-kv-grid">
      <span>Subject</span>
      <code>{{ cert.subject.raw || "-" }}</code>

      <span>Issuer</span>
      <code>{{ cert.issuer.raw || "-" }}</code>

      <span>有效期</span>
      <code>{{ formatDate(cert.validFromIso, cert.validFrom) }} → {{ formatDate(cert.validToIso, cert.validTo) }}</code>

      <span>序列号 HEX</span>
      <code>{{ cert.serialNumberHex || "-" }}</code>

      <template v-if="cert.sha256Fingerprint">
        <span>SHA-256 指纹</span>
        <div class="fp-row">
          <code class="fp-code">{{ cert.sha256Fingerprint }}</code>
          <button type="button" class="fp-copy" @click="copyText(cert.sha256Fingerprint, 'SHA-256 指纹已复制')">复制</button>
        </div>
      </template>

      <template v-if="cert.sha1Fingerprint">
        <span>SHA-1 指纹</span>
        <div class="fp-row">
          <code class="fp-code">{{ cert.sha1Fingerprint }}</code>
          <button type="button" class="fp-copy" @click="copyText(cert.sha1Fingerprint, 'SHA-1 指纹已复制')">复制</button>
        </div>
      </template>

      <span>签名算法</span>
      <code>{{ cert.signatureAlgorithm || "-" }}</code>

      <template v-if="hasSan">
        <span>SAN</span>
        <div class="san-chips">
          <span v-for="v in cert.san.dns" :key="`dns-${v}`" class="san-chip dns">DNS: {{ v }}</span>
          <span v-for="v in cert.san.ips" :key="`ip-${v}`" class="san-chip ip">IP: {{ v }}</span>
          <span v-for="v in cert.san.emails" :key="`em-${v}`" class="san-chip">Email: {{ v }}</span>
          <span v-for="v in cert.san.uris" :key="`uri-${v}`" class="san-chip">URI: {{ v }}</span>
        </div>
      </template>

      <template v-if="cert.basicConstraints">
        <span>Basic Constraints</span>
        <code>{{ cert.basicConstraints }}</code>
      </template>

      <template v-if="cert.keyUsage">
        <span>Key Usage</span>
        <code>{{ cert.keyUsage }}</code>
      </template>

      <template v-if="cert.extendedKeyUsage">
        <span>Extended Key Usage</span>
        <code>{{ cert.extendedKeyUsage }}</code>
      </template>
    </div>
  </article>
</template>

<script setup lang="ts">
import { useMessage } from "naive-ui";
import { computed } from "vue";
import type { ParsedCertificateInfo } from "@/api";
import { appLocale } from "@/i18n";
import { writeClipboard } from "@/utils/clipboard";

const props = defineProps<{
  cert: ParsedCertificateInfo;
  title?: string;
  badge?: string;
}>();

const toast = useMessage();

const hasSan = computed(() =>
  Boolean(
    props.cert.san?.dns?.length ||
      props.cert.san?.ips?.length ||
      props.cert.san?.emails?.length ||
      props.cert.san?.uris?.length,
  ),
);

const statusClass = computed(() => {
  const s = props.cert.status;
  if (s === "expired") return "error";
  if (s === "expiringSoon" || s === "notYetValid") return "warning";
  return "success";
});

const statusText = computed(() => {
  const s = props.cert.status;
  const days = props.cert.daysRemaining;
  if (s === "expired") return "已过期";
  if (s === "notYetValid") return "尚未生效";
  if (s === "expiringSoon") return typeof days === "number" ? `即将过期 · 剩 ${days} 天` : "即将过期";
  return typeof days === "number" ? `有效 · 剩 ${days} 天` : "有效";
});

function formatDate(iso?: string, fallback = "") {
  if (!iso) return fallback || "-";
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return fallback || iso;
  return new Intl.DateTimeFormat(appLocale.value, {
    year: "numeric",
    month: "2-digit",
    day: "2-digit",
    hour: "2-digit",
    minute: "2-digit",
  }).format(d);
}

async function copyText(text: string, okText: string) {
  const ok = await writeClipboard(text);
  if (ok) toast.success(okText);
  else toast.warning("当前浏览器不支持剪贴板写入");
}

function downloadPem() {
  if (!props.cert.pem) return;
  const base = (props.cert.subject.commonName || "certificate").replace(/[^a-zA-Z0-9._-]+/g, "_");
  const blob = new Blob([props.cert.pem], { type: "application/x-pem-file;charset=utf-8" });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = `${base}.pem`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  window.setTimeout(() => URL.revokeObjectURL(url), 1000);
}
</script>

<style scoped>
.cert-info-card {
  padding: 14px 16px;
  display: grid;
  gap: 12px;
  border: 1px solid #dde6ee;
  border-radius: 10px;
  background: #ffffff;
}

.cert-card-head {
  display: flex;
  align-items: flex-start;
  justify-content: space-between;
  gap: 10px;
  flex-wrap: wrap;
  padding-bottom: 10px;
  border-bottom: 1px solid #edf2f6;
}

.cert-card-title {
  display: grid;
  gap: 6px;
  min-width: 0;
}

.cert-card-title strong {
  font-size: 14px;
  color: #162936;
  word-break: break-all;
}

.cert-badges {
  display: flex;
  flex-wrap: wrap;
  gap: 6px;
}

.cert-pill {
  padding: 2px 8px;
  border-radius: 999px;
  font-size: 11px;
  font-weight: 700;
}

.cert-pill.success {
  background: #e6f8ed;
  color: #15733d;
}

.cert-pill.warning {
  background: #fef4dd;
  color: #a16207;
}

.cert-pill.error {
  background: #fde8e8;
  color: #b91c1c;
}

.cert-pill.purple {
  background: #f0e8ff;
  color: #6d28d9;
}

.cert-pill.neutral {
  background: #eef3f7;
  color: #465b6b;
}

.cert-card-actions {
  display: flex;
  gap: 6px;
  flex: 0 0 auto;
}

.cert-mini-btn {
  padding: 3px 9px;
  border: 1px solid #d5e1ea;
  border-radius: 6px;
  background: #f7fafc;
  color: #2b4a62;
  font-size: 11.5px;
  font-weight: 600;
  cursor: pointer;
}

.cert-mini-btn:hover {
  background: #e7f0f7;
}

.cert-kv-grid {
  display: grid;
  grid-template-columns: 118px minmax(0, 1fr);
  gap: 8px 12px;
  align-items: start;
}

.cert-kv-grid > span {
  font-size: 12px;
  font-weight: 600;
  color: #657886;
}

.cert-kv-grid code {
  font-family: "SFMono-Regular", Consolas, Menlo, monospace;
  font-size: 12px;
  color: #1e313f;
  word-break: break-all;
}

.fp-row {
  display: flex;
  align-items: flex-start;
  gap: 8px;
  min-width: 0;
}

.fp-code {
  flex: 1;
  font-size: 11px !important;
  color: #364e60 !important;
}

.fp-copy {
  padding: 1px 7px;
  border: 1px solid #d5e1ea;
  border-radius: 4px;
  background: #f6f9fb;
  color: #2e526e;
  font-size: 11px;
  font-weight: 600;
  cursor: pointer;
  flex: 0 0 auto;
}

.fp-copy:hover {
  background: #e4eff7;
}

.san-chips {
  display: flex;
  flex-wrap: wrap;
  gap: 5px;
}

.san-chip {
  padding: 2px 7px;
  border-radius: 5px;
  background: #eef3f7;
  color: #354b5c;
  font-family: "SFMono-Regular", Consolas, Menlo, monospace;
  font-size: 11.5px;
  word-break: break-all;
}

.san-chip.dns {
  background: #eff6ff;
  color: #1d4ed8;
}

.san-chip.ip {
  background: #ebf7f2;
  color: #166048;
}

@media (max-width: 640px) {
  .cert-kv-grid {
    grid-template-columns: 1fr;
    gap: 3px;
  }

  .cert-kv-grid > span {
    margin-top: 6px;
  }

  .cert-kv-grid > span:first-child {
    margin-top: 0;
  }

  .cert-mini-btn,
  .fp-copy {
    min-height: 32px;
    padding: 4px 10px;
    font-size: 12px;
  }
}
</style>
