import { computed, ref, shallowRef, watch } from "vue";
import {
  dateZhCN,
  zhCN,
  type NDateLocale,
  type NLocale,
} from "naive-ui";

export type AppLocale =
  | "zh-CN"
  | "zh-TW"
  | "en-US"
  | "de-DE"
  | "fr-FR"
  | "es-ES"
  | "it-IT"
  | "pt-BR"
  | "ru-RU"
  | "ja-JP"
  | "ko-KR";

export interface LocaleOption {
  value: AppLocale;
  label: string;
  shortLabel: string;
  drawioLang: string;
}

export const appLocaleOptions: LocaleOption[] = [
  { value: "zh-CN", label: "简体中文", shortLabel: "简中", drawioLang: "zh" },
  { value: "zh-TW", label: "繁體中文", shortLabel: "繁中", drawioLang: "zh-tw" },
  { value: "en-US", label: "English", shortLabel: "EN", drawioLang: "en" },
  { value: "de-DE", label: "Deutsch", shortLabel: "DE", drawioLang: "de" },
  { value: "fr-FR", label: "Français", shortLabel: "FR", drawioLang: "fr" },
  { value: "es-ES", label: "Español", shortLabel: "ES", drawioLang: "es" },
  { value: "it-IT", label: "Italiano", shortLabel: "IT", drawioLang: "it" },
  { value: "pt-BR", label: "Português", shortLabel: "PT", drawioLang: "pt-br" },
  { value: "ru-RU", label: "Русский", shortLabel: "RU", drawioLang: "ru" },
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
  if (nav.startsWith("zh")) {
    if (nav.includes("tw") || nav.includes("hk") || nav.includes("mo") || nav.includes("hant")) return "zh-TW";
    return "zh-CN";
  }
  if (nav.startsWith("de")) return "de-DE";
  if (nav.startsWith("fr")) return "fr-FR";
  if (nav.startsWith("es")) return "es-ES";
  if (nav.startsWith("it")) return "it-IT";
  if (nav.startsWith("pt")) return "pt-BR";
  if (nav.startsWith("ru")) return "ru-RU";
  if (nav.startsWith("ja")) return "ja-JP";
  if (nav.startsWith("ko")) return "ko-KR";
  return "en-US";
}

export const appLocale = ref<AppLocale>(initialLocale());
export const currentLocaleOption = computed(
  () => appLocaleOptions.find((item) => item.value === appLocale.value) ?? appLocaleOptions[0],
);

interface NaiveLocaleBundle {
  locale: NLocale;
  dateLocale: NDateLocale;
}

const naiveLocaleCache = new Map<AppLocale, NaiveLocaleBundle>([
  ["zh-CN", { locale: zhCN, dateLocale: dateZhCN }],
]);
const naiveLocalePromises = new Map<AppLocale, Promise<NaiveLocaleBundle>>();

const activeNaiveLocale = shallowRef<NLocale>(zhCN);
const activeNaiveDateLocale = shallowRef<NDateLocale>(dateZhCN);

export const naiveLocale = computed(() => activeNaiveLocale.value);
export const naiveDateLocale = computed(() => activeNaiveDateLocale.value);

async function loadNaiveLocaleBundle(locale: AppLocale): Promise<NaiveLocaleBundle> {
  const cached = naiveLocaleCache.get(locale);
  if (cached) return cached;
  let promise = naiveLocalePromises.get(locale);
  if (!promise) {
    promise = (async () => {
      let bundle: NaiveLocaleBundle;
      switch (locale) {
        case "zh-TW": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/zhTW"),
            import("naive-ui/es/locales/date/zhTW"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "en-US": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/enUS"),
            import("naive-ui/es/locales/date/enUS"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "de-DE": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/deDE"),
            import("naive-ui/es/locales/date/deDE"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "fr-FR": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/frFR"),
            import("naive-ui/es/locales/date/frFR"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "es-ES": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/esAR"),
            import("naive-ui/es/locales/date/esAR"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "it-IT": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/itIT"),
            import("naive-ui/es/locales/date/itIT"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "pt-BR": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/ptBR"),
            import("naive-ui/es/locales/date/ptBR"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "ru-RU": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/ruRU"),
            import("naive-ui/es/locales/date/ruRU"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "ja-JP": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/jaJP"),
            import("naive-ui/es/locales/date/jaJP"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        case "ko-KR": {
          const [common, date] = await Promise.all([
            import("naive-ui/es/locales/common/koKR"),
            import("naive-ui/es/locales/date/koKR"),
          ]);
          bundle = { locale: common.default, dateLocale: date.default };
          break;
        }
        default:
          bundle = { locale: zhCN, dateLocale: dateZhCN };
          break;
      }
      naiveLocaleCache.set(locale, bundle);
      return bundle;
    })();
    naiveLocalePromises.set(locale, promise);
  }
  return promise;
}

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
      if (locale === "zh-TW") {
        const [mod, overrides] = await Promise.all([import("./zhTW.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.zhTWMessages, overrides.curatedZhTWMessages);
      } else if (locale === "en-US") {
        const [mod, overrides] = await Promise.all([import("./english.generated"), import("./english.overrides")]);
        loaded = buildLoadedDictionary(mod.englishMessages, overrides.curatedEnglishMessages);
      } else if (locale === "de-DE") {
        const [mod, overrides] = await Promise.all([import("./german.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.germanMessages, overrides.curatedGermanMessages);
      } else if (locale === "fr-FR") {
        const [mod, overrides] = await Promise.all([import("./french.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.frenchMessages, overrides.curatedFrenchMessages);
      } else if (locale === "es-ES") {
        const [mod, overrides] = await Promise.all([import("./spanish.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.spanishMessages, overrides.curatedSpanishMessages);
      } else if (locale === "it-IT") {
        const [mod, overrides] = await Promise.all([import("./italian.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.italianMessages, overrides.curatedItalianMessages);
      } else if (locale === "pt-BR") {
        const [mod, overrides] = await Promise.all([import("./portuguese.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.portugueseMessages, overrides.curatedPortugueseMessages);
      } else if (locale === "ru-RU") {
        const [mod, overrides] = await Promise.all([import("./russian.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.russianMessages, overrides.curatedRussianMessages);
      } else if (locale === "ja-JP") {
        const [mod, overrides] = await Promise.all([import("./japanese.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.japaneseMessages, overrides.curatedJapaneseMessages);
      } else {
        const [mod, overrides] = await Promise.all([import("./korean.generated"), import("./localeOverrides")]);
        loaded = buildLoadedDictionary(mod.koreanMessages, overrides.curatedKoreanMessages);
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
  "zh-TW": {
    addFavorite: (name) => `將${name}加入最愛`,
    removeFavorite: (name) => `從最愛中移除${name}`,
    recentCount: (n) => `最近 ${n} 個`,
    weeklyReplacements: (n) => `本週發生 · ${n} 次替代`,
    weekdaysShort: { 一: "週一", 二: "週二", 三: "週三", 四: "週四", 五: "週五", 六: "週六", 日: "週日" },
    weekdaysFull: { 一: "星期一", 二: "星期二", 三: "星期三", 四: "星期四", 五: "星期五", 六: "星期六", 日: "星期日" },
    months: ["1月", "2月", "3月", "4月", "5月", "6月", "7月", "8月", "9月", "10月", "11月", "12月"],
    formatDate: (m, d, w) => `${m}月${d}日${dynamicTemplates["zh-TW"].weekdaysFull[w]}`,
    targetLabel: "目標",
    networkLabel: "網路",
    copyLabel: "複製",
    moveLabel: "移動",
    leftLabel: "左側",
    rightLabel: "右側",
    filterLabel: (name) => `篩選 ${name}`,
    availableSize: (size) => `${size} 可用`,
    diffCounts: { 不同: "不同", 仅左: "僅左", 仅右: "僅右", 相同: "相同" },
    totalLines: (n) => `共 ${n} 行`,
    lineNumberRange: (n) => `請輸入 1 到 ${n} 之間的行號`,
    selectLine: (n, hint) => `選取第 ${n} 行${hint ? "；拖曳或 Shift+點擊選取多行" : ""}`,
    characterCount: (n) => `${n} 字元`,
    digitCount: (n) => `${n} 位`,
    searchResults: (n) => `搜尋結果 (${n})`,
    accountCount: (n) => `${n} 個帳號`,
    docCount: (n) => `${n} 篇文件`,
    reachablePct: (n) => `${n}% 可達`,
    exportedBoard: (name) => `已匯出計畫表「${name}」`,
    exportedAllBoards: (n) => `已匯出全部 ${n} 個計畫表`,
    importedBoards: (ow, n) => `已${ow ? "覆寫" : "追加"}匯入 ${n} 個計畫表`,
    overwriteBoard: (name) => `覆寫目前計畫表「${name}」`,
    singleBoardSummary: (name, tasks, tags) => `單表檔案：計畫表「${name}」，共 ${tasks} 項任務、${tags} 個標籤。`,
    fullBackupSummary: (b, t, g, f) => `完整備份：共 ${b} 個計畫表、${t} 項任務、${g} 個標籤、${f} 個篩選器。`,
    oneDomainPerLine: "每行一個網域",
    oneIpPerLine: "每行一個 IP",
    itemsSuffix: "$1 項",
    timesSuffix: "$1 次",
    daysSuffix: "$1 天",
    description: "Space Station 輕量工具艙",
    dropToPane: '"拖放到此分割畫面"',
    dropImage: '"放開即可上傳並插入圖片"',
  },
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
  "es-ES": {
    addFavorite: (name) => `Añadir ${name} a favoritos`,
    removeFavorite: (name) => `Quitar ${name} de favoritos`,
    recentCount: (n) => `${n} recientes`,
    weeklyReplacements: (n) => `Esta semana · ${n} sustituciones`,
    weekdaysShort: { 一: "Lun", 二: "Mar", 三: "Mié", 四: "Jue", 五: "Vie", 六: "Sáb", 日: "Dom" },
    weekdaysFull: { 一: "Lunes", 二: "Martes", 三: "Miércoles", 四: "Jueves", 五: "Viernes", 六: "Sábado", 日: "Domingo" },
    months: ["enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre", "octubre", "noviembre", "diciembre"],
    formatDate: (m, d, w) => `${dynamicTemplates["es-ES"].weekdaysFull[w]}, ${d} de ${dynamicTemplates["es-ES"].months[m - 1]}`,
    targetLabel: "Objetivos",
    networkLabel: "Red",
    copyLabel: "Copiar",
    moveLabel: "Mover",
    leftLabel: "Izquierda",
    rightLabel: "Derecha",
    filterLabel: (name) => `Filtrar ${name}`,
    availableSize: (size) => `${size} disponibles`,
    diffCounts: { 不同: "Diferentes", 仅左: "Solo izq.", 仅右: "Solo der.", 相同: "Iguales" },
    totalLines: (n) => `${n} líneas en total`,
    lineNumberRange: (n) => `Introduce un número de línea entre 1 y ${n}`,
    selectLine: (n, hint) => `Seleccionar línea ${n}${hint ? "; arrastra o Mayús+clic para seleccionar varias" : ""}`,
    characterCount: (n) => `${n} caracteres`,
    digitCount: (n) => `${n} dígitos`,
    searchResults: (n) => `Resultados (${n})`,
    accountCount: (n) => `${n} cuentas`,
    docCount: (n) => `${n} documentos`,
    reachablePct: (n) => `${n}% accesibles`,
    exportedBoard: (name) => `Plan «${name}» exportado`,
    exportedAllBoards: (n) => `Exportados los ${n} planes`,
    importedBoards: (ow, n) => `${n} planes ${ow ? "sobrescritos" : "importados"}`,
    overwriteBoard: (name) => `Sobrescribir el plan actual «${name}»`,
    singleBoardSummary: (name, tasks, tags) => `Plan único: «${name}» (${tasks} tareas, ${tags} etiquetas).`,
    fullBackupSummary: (b, t, g, f) => `Copia completa: ${b} planes, ${t} tareas, ${g} etiquetas, ${f} filtros.`,
    oneDomainPerLine: "Un dominio por línea",
    oneIpPerLine: "Una dirección IP por línea",
    itemsSuffix: "$1 elementos",
    timesSuffix: "$1 veces",
    daysSuffix: "$1 días",
    description: "Space Station caja de herramientas ligera",
    dropToPane: '"Soltar en este panel"',
    dropImage: '"Suelta imágenes para subir e insertar"',
  },
  "it-IT": {
    addFavorite: (name) => `Aggiungi ${name} ai preferiti`,
    removeFavorite: (name) => `Rimuovi ${name} dai preferiti`,
    recentCount: (n) => `${n} recenti`,
    weeklyReplacements: (n) => `Questa settimana · ${n} sostituzioni`,
    weekdaysShort: { 一: "Lun", 二: "Mar", 三: "Mer", 四: "Gio", 五: "Ven", 六: "Sab", 日: "Dom" },
    weekdaysFull: { 一: "Lunedì", 二: "Martedì", 三: "Mercoledì", 四: "Giovedì", 五: "Venerdì", 六: "Sabato", 日: "Domenica" },
    months: ["gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre", "ottobre", "novembre", "dicembre"],
    formatDate: (m, d, w) => `${dynamicTemplates["it-IT"].weekdaysFull[w]} ${d} ${dynamicTemplates["it-IT"].months[m - 1]}`,
    targetLabel: "Destinazioni",
    networkLabel: "Rete",
    copyLabel: "Copia",
    moveLabel: "Sposta",
    leftLabel: "Sinistra",
    rightLabel: "Destra",
    filterLabel: (name) => `Filtra ${name}`,
    availableSize: (size) => `${size} disponibili`,
    diffCounts: { 不同: "Diversi", 仅左: "Solo sin.", 仅右: "Solo des.", 相同: "Uguali" },
    totalLines: (n) => `${n} righe in totale`,
    lineNumberRange: (n) => `Inserisci un numero di riga da 1 a ${n}`,
    selectLine: (n, hint) => `Seleziona riga ${n}${hint ? "; trascina o Maiusc+clic per selezionare più righe" : ""}`,
    characterCount: (n) => `${n} caratteri`,
    digitCount: (n) => `${n} cifre`,
    searchResults: (n) => `Risultati (${n})`,
    accountCount: (n) => `${n} account`,
    docCount: (n) => `${n} documenti`,
    reachablePct: (n) => `${n}% raggiungibili`,
    exportedBoard: (name) => `Piano «${name}» esportato`,
    exportedAllBoards: (n) => `Esportati tutti i ${n} piani`,
    importedBoards: (ow, n) => `${n} piani ${ow ? "sovrascritti" : "importati"}`,
    overwriteBoard: (name) => `Sovrascrivi il piano corrente «${name}»`,
    singleBoardSummary: (name, tasks, tags) => `Piano singolo: «${name}» (${tasks} attività, ${tags} tag).`,
    fullBackupSummary: (b, t, g, f) => `Backup completo: ${b} piani, ${t} attività, ${g} tag, ${f} filtri.`,
    oneDomainPerLine: "Un dominio per riga",
    oneIpPerLine: "Un indirizzo IP per riga",
    itemsSuffix: "$1 elementi",
    timesSuffix: "$1 volte",
    daysSuffix: "$1 giorni",
    description: "Space Station cassetta degli attrezzi leggera",
    dropToPane: '"Rilascia in questo pannello"',
    dropImage: '"Rilascia immagini per caricare e inserire"',
  },
  "pt-BR": {
    addFavorite: (name) => `Adicionar ${name} aos favoritos`,
    removeFavorite: (name) => `Remover ${name} dos favoritos`,
    recentCount: (n) => `${n} recentes`,
    weeklyReplacements: (n) => `Esta semana · ${n} substituições`,
    weekdaysShort: { 一: "Seg", 二: "Ter", 三: "Qua", 四: "Qui", 五: "Sex", 六: "Sáb", 日: "Dom" },
    weekdaysFull: { 一: "Segunda-feira", 二: "Terça-feira", 三: "Quarta-feira", 四: "Quinta-feira", 五: "Sexta-feira", 六: "Sábado", 日: "Domingo" },
    months: ["janeiro", "fevereiro", "março", "abril", "maio", "junho", "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"],
    formatDate: (m, d, w) => `${dynamicTemplates["pt-BR"].weekdaysFull[w]}, ${d} de ${dynamicTemplates["pt-BR"].months[m - 1]}`,
    targetLabel: "Alvos",
    networkLabel: "Rede",
    copyLabel: "Copiar",
    moveLabel: "Mover",
    leftLabel: "Esquerda",
    rightLabel: "Direita",
    filterLabel: (name) => `Filtrar ${name}`,
    availableSize: (size) => `${size} disponíveis`,
    diffCounts: { 不同: "Diferentes", 仅左: "Só esq.", 仅右: "Só dir.", 相同: "Iguais" },
    totalLines: (n) => `${n} linhas no total`,
    lineNumberRange: (n) => `Digite um número de linha de 1 a ${n}`,
    selectLine: (n, hint) => `Selecionar linha ${n}${hint ? "; arraste ou Shift+clique para várias linhas" : ""}`,
    characterCount: (n) => `${n} caracteres`,
    digitCount: (n) => `${n} dígitos`,
    searchResults: (n) => `Resultados (${n})`,
    accountCount: (n) => `${n} contas`,
    docCount: (n) => `${n} documentos`,
    reachablePct: (n) => `${n}% acessíveis`,
    exportedBoard: (name) => `Plano "${name}" exportado`,
    exportedAllBoards: (n) => `Todos os ${n} planos exportados`,
    importedBoards: (ow, n) => `${n} planos ${ow ? "sobrescritos" : "importados"}`,
    overwriteBoard: (name) => `Sobrescrever o plano atual "${name}"`,
    singleBoardSummary: (name, tasks, tags) => `Plano único: "${name}" (${tasks} tarefas, ${tags} tags).`,
    fullBackupSummary: (b, t, g, f) => `Backup completo: ${b} planos, ${t} tarefas, ${g} tags, ${f} filtros.`,
    oneDomainPerLine: "Um domínio por linha",
    oneIpPerLine: "Um endereço IP por linha",
    itemsSuffix: "$1 itens",
    timesSuffix: "$1 vezes",
    daysSuffix: "$1 dias",
    description: "Space Station caixa de ferramentas leve",
    dropToPane: '"Soltar neste painel"',
    dropImage: '"Solte imagens para enviar e inserir"',
  },
  "ru-RU": {
    addFavorite: (name) => `Добавить ${name} в избранное`,
    removeFavorite: (name) => `Удалить ${name} из избранного`,
    recentCount: (n) => `Недавние: ${n}`,
    weeklyReplacements: (n) => `На этой неделе · ${n} замен`,
    weekdaysShort: { 一: "Пн", 二: "Вт", 三: "Ср", 四: "Чт", 五: "Пт", 六: "Сб", 日: "Вс" },
    weekdaysFull: { 一: "Понедельник", 二: "Вторник", 三: "Среда", 四: "Четверг", 五: "Пятница", 六: "Суббота", 日: "Воскресенье" },
    months: ["января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря"],
    formatDate: (m, d, w) => `${dynamicTemplates["ru-RU"].weekdaysFull[w]}, ${d} ${dynamicTemplates["ru-RU"].months[m - 1]}`,
    targetLabel: "Цели",
    networkLabel: "Сеть",
    copyLabel: "Копировать",
    moveLabel: "Переместить",
    leftLabel: "Слева",
    rightLabel: "Справа",
    filterLabel: (name) => `Фильтр: ${name}`,
    availableSize: (size) => `Доступно ${size}`,
    diffCounts: { 不同: "Отличия", 仅左: "Только слева", 仅右: "Только справа", 相同: "Совпадают" },
    totalLines: (n) => `Всего строк: ${n}`,
    lineNumberRange: (n) => `Введите номер строки от 1 до ${n}`,
    selectLine: (n, hint) => `Выбрать строку ${n}${hint ? " (перетащите или Shift+клик для нескольких строк)" : ""}`,
    characterCount: (n) => `${n} симв.`,
    digitCount: (n) => `${n} цифр`,
    searchResults: (n) => `Результаты (${n})`,
    accountCount: (n) => `Аккаунтов: ${n}`,
    docCount: (n) => `Документов: ${n}`,
    reachablePct: (n) => `${n}% доступно`,
    exportedBoard: (name) => `План «${name}» экспортирован`,
    exportedAllBoards: (n) => `Экспортированы все ${n} планов`,
    importedBoards: (ow, n) => `${ow ? "Перезаписано" : "Импортировано"} планов: ${n}`,
    overwriteBoard: (name) => `Перезаписать текущий план «${name}»`,
    singleBoardSummary: (name, tasks, tags) => `Один план: «${name}» (задач: ${tasks}, тегов: ${tags}).`,
    fullBackupSummary: (b, t, g, f) => `Полная копия: планов ${b}, задач ${t}, тегов ${g}, фильтров ${f}.`,
    oneDomainPerLine: "По одному домену на строку",
    oneIpPerLine: "По одному IP на строку",
    itemsSuffix: "$1 шт.",
    timesSuffix: "$1 раз",
    daysSuffix: "$1 дн.",
    description: "Space Station лёгкий набор инструментов",
    dropToPane: '"Перетащите в эту панель"',
    dropImage: '"Отпустите, чтобы загрузить и вставить"',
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
  const naiveBundlePromise = loadNaiveLocaleBundle(locale);
  if (locale !== "zh-CN") {
    const [naiveBundle] = await Promise.all([naiveBundlePromise, loadLocaleDictionary(locale)]);
    if (seq !== applySequence) return;
    activeNaiveLocale.value = naiveBundle.locale;
    activeNaiveDateLocale.value = naiveBundle.dateLocale;
  } else {
    const naiveBundle = await naiveBundlePromise;
    if (seq !== applySequence) return;
    activeNaiveLocale.value = naiveBundle.locale;
    activeNaiveDateLocale.value = naiveBundle.dateLocale;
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
