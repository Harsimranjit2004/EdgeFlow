import React from "react";
import { Pressable, StyleSheet, Text, View } from "react-native";
import { colors, radius, spacing } from "../theme";

export function Card({
  title,
  subtitle,
  children,
  tone = "default",
}: {
  title?: string;
  subtitle?: string;
  children?: React.ReactNode;
  tone?: "default" | "warn" | "danger" | "accent";
}) {
  const toneStyle =
    tone === "warn"
      ? { borderColor: "#7a5a25", backgroundColor: colors.warnDark }
      : tone === "danger"
        ? { borderColor: "#7a3030", backgroundColor: colors.dangerDark }
        : tone === "accent"
          ? { borderColor: "#1d6b58", backgroundColor: colors.accentDark }
          : null;
  return (
    <View style={[styles.card, toneStyle]}>
      {title ? <Text style={styles.cardTitle}>{title}</Text> : null}
      {subtitle ? <Text style={styles.cardSubtitle}>{subtitle}</Text> : null}
      {children}
    </View>
  );
}

export function Badge({
  label,
  tone = "neutral",
}: {
  label: string;
  tone?: "neutral" | "ok" | "warn" | "danger" | "info";
}) {
  const palette =
    tone === "ok"
      ? { fg: colors.accent, bg: colors.accentDark }
      : tone === "warn"
        ? { fg: colors.warn, bg: colors.warnDark }
        : tone === "danger"
          ? { fg: colors.danger, bg: colors.dangerDark }
          : tone === "info"
            ? { fg: colors.info, bg: colors.infoDark }
            : { fg: colors.muted, bg: colors.surfaceRaised };
  return (
    <View style={[styles.badge, { backgroundColor: palette.bg }]}>
      <Text style={[styles.badgeText, { color: palette.fg }]}>{label}</Text>
    </View>
  );
}

export function KeyValue({ label, value, tone }: { label: string; value: string; tone?: "muted" | "warn" }) {
  return (
    <View style={styles.kvRow}>
      <Text style={styles.kvLabel}>{label}</Text>
      <Text style={[styles.kvValue, tone === "muted" && { color: colors.faint }, tone === "warn" && { color: colors.warn }]}>
        {value}
      </Text>
    </View>
  );
}

export function Button({
  title,
  onPress,
  disabled = false,
  variant = "primary",
  accessibilityLabel,
}: {
  title: string;
  onPress: () => void;
  disabled?: boolean;
  variant?: "primary" | "secondary" | "danger" | "ghost";
  accessibilityLabel?: string;
}) {
  return (
    <Pressable
      accessibilityRole="button"
      accessibilityLabel={accessibilityLabel ?? title}
      accessibilityState={{ disabled }}
      disabled={disabled}
      onPress={onPress}
      style={({ pressed }) => [
        styles.button,
        variant === "primary" && { backgroundColor: colors.accent },
        variant === "secondary" && { backgroundColor: colors.surfaceRaised, borderColor: colors.border, borderWidth: 1 },
        variant === "danger" && { backgroundColor: colors.dangerDark, borderColor: "#7a3030", borderWidth: 1 },
        variant === "ghost" && { backgroundColor: "transparent", borderColor: colors.border, borderWidth: 1 },
        pressed && !disabled && { opacity: 0.8 },
        disabled && { opacity: 0.42 },
      ]}
    >
      <Text
        style={[
          styles.buttonText,
          variant === "primary" ? { color: "#06251d" } : { color: colors.text },
        ]}
      >
        {title}
      </Text>
    </Pressable>
  );
}

export function Pill({
  label,
  selected,
  onPress,
  accessibilityLabel,
}: {
  label: string;
  selected: boolean;
  onPress: () => void;
  accessibilityLabel?: string;
}) {
  return (
    <Pressable
      accessibilityRole="button"
      accessibilityLabel={accessibilityLabel ?? label}
      accessibilityState={{ selected }}
      onPress={onPress}
      style={({ pressed }) => [
        styles.pill,
        selected ? { backgroundColor: colors.accentDark, borderColor: colors.accent } : { backgroundColor: colors.surface, borderColor: colors.border },
        pressed && { opacity: 0.8 },
      ]}
    >
      <Text style={[styles.pillText, selected && { color: colors.accent }]}>{label}</Text>
    </Pressable>
  );
}

export function UnavailableMetric({ label, reason }: { label: string; reason: string }) {
  return (
    <View style={styles.metricRow}>
      <Text style={styles.metricLabel}>{label}</Text>
      <View style={{ flex: 1, alignItems: "flex-end" }}>
        <Text style={styles.metricUnavailable}>Unavailable</Text>
        <Text style={styles.metricReason}>{reason}</Text>
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  card: {
    backgroundColor: colors.surface,
    borderRadius: radius.md,
    borderWidth: 1,
    borderColor: colors.border,
    padding: spacing.md,
    gap: spacing.sm,
  },
  cardTitle: { color: colors.text, fontSize: 16, fontWeight: "700" },
  cardSubtitle: { color: colors.muted, fontSize: 12, lineHeight: 17 },
  badge: { alignSelf: "flex-start", paddingHorizontal: 8, paddingVertical: 3, borderRadius: 999 },
  badgeText: { fontSize: 10, fontWeight: "700", letterSpacing: 0.4, textTransform: "uppercase" },
  kvRow: { flexDirection: "row", justifyContent: "space-between", gap: 14, paddingVertical: 4 },
  kvLabel: { color: colors.muted, fontSize: 12, flexShrink: 0, maxWidth: "44%" },
  kvValue: { color: colors.text, fontSize: 12, flex: 1, textAlign: "right", fontWeight: "500" },
  button: { minHeight: 48, borderRadius: radius.sm, alignItems: "center", justifyContent: "center", paddingHorizontal: 14, paddingVertical: 11 },
  buttonText: { fontSize: 14, fontWeight: "700" },
  pill: { minHeight: 38, paddingHorizontal: 12, borderRadius: 999, borderWidth: 1, alignItems: "center", justifyContent: "center" },
  pillText: { color: colors.muted, fontSize: 12, fontWeight: "700" },
  metricRow: { flexDirection: "row", justifyContent: "space-between", gap: 12, paddingVertical: 8, borderBottomWidth: StyleSheet.hairlineWidth, borderBottomColor: colors.border },
  metricLabel: { color: colors.muted, fontSize: 12, maxWidth: "42%" },
  metricUnavailable: { color: colors.faint, fontSize: 12, fontWeight: "700" },
  metricReason: { color: colors.faint, fontSize: 10, marginTop: 2, textAlign: "right" },
});
