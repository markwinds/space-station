import type { GlobalThemeOverrides } from "naive-ui";

export const appLightThemeOverrides: GlobalThemeOverrides = {
  common: {
    primaryColor: "#2563eb",
    primaryColorHover: "#1d4ed8",
    primaryColorPressed: "#1e40af",
    primaryColorSuppl: "#3b82f6",
    infoColor: "#0284c7",
    infoColorHover: "#0369a1",
    infoColorPressed: "#075985",
    successColor: "#16a34a",
    successColorHover: "#15803d",
    successColorPressed: "#166534",
    warningColor: "#d97706",
    warningColorHover: "#b45309",
    warningColorPressed: "#92400e",
    errorColor: "#dc2626",
    errorColorHover: "#b91c1c",
    errorColorPressed: "#991b1b",
    textColorBase: "#1e2b35",
    textColor1: "#182734",
    textColor2: "#334756",
    textColor3: "#60707e",
    borderColor: "#d8e1ea",
    dividerColor: "#e2e8f0",
    borderRadius: "10px",
    borderRadiusSmall: "8px",
  },
  Button: {
    borderRadiusMedium: "10px",
    borderRadiusSmall: "8px",
    borderRadiusTiny: "6px",
    fontWeight: "600",
  },
  Card: {
    borderRadius: "12px",
    borderColor: "rgba(48, 67, 86, 0.14)",
    titleTextColor: "#182734",
  },
  Tabs: {
    tabTextColorActiveLine: "#2563eb",
    tabTextColorHoverLine: "#1d4ed8",
    barColor: "#2563eb",
    colorSegment: "#e6edf4",
    tabColorSegment: "#ffffff",
    tabTextColorSegment: "#475569",
    tabTextColorActiveSegment: "#1d4ed8",
  },
  Switch: {
    railColorActive: "#2563eb",
  },
  Slider: {
    fillColor: "#2563eb",
    fillColorHover: "#1d4ed8",
  },
  Dialog: {
    borderRadius: "12px",
  },
  Modal: {
    borderRadius: "12px",
  },
};
