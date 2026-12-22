import React, { useState } from "react";
import { Image, StyleSheet, View } from "react-native";
import type { LayoutChangeEvent } from "react-native";
import { fitRect } from "../edgeflow/photoMath.js";
import { FaceEffectOverlay, type FaceEffectId } from "./FaceEffectOverlay";
import { colors, radius } from "../theme";

interface Props {
  uri: string;
  width: number;
  height: number;
  landmarks: { x: number; y: number; z: number }[] | null;
  effect: FaceEffectId;
  showMesh?: boolean;
  opacity?: number;
  intervalHeight?: number;
  innerRef?: React.Ref<React.ComponentRef<typeof View>>;
  rounded?: boolean;
}

/** Letterboxed photo with an optional FaceMesh overlay, sized by layout. */
export function PhotoStage({
  uri,
  width,
  height,
  landmarks,
  effect,
  showMesh = false,
  opacity = 1,
  intervalHeight = 360,
  innerRef,
  rounded = true,
}: Props) {
  const [container, setContainer] = useState({ width: 0, height: 0 });
  const onLayout = (event: LayoutChangeEvent) => {
    const { width: w, height: h } = event.nativeEvent.layout;
    setContainer({ width: w, height: h });
  };
  const rect = fitRect(container.width, container.height, width, height);

  return (
    <View style={[styles.stage, rounded && styles.rounded]} onLayout={onLayout}>
      <View ref={innerRef} collapsable={false} style={StyleSheet.absoluteFill}>
        {rect.width > 0 ? (
          <>
            <Image
              source={{ uri }}
              style={[styles.image, { left: rect.x, top: rect.y, width: rect.width, height: rect.height }]}
              resizeMode="cover"
              accessibilityLabel="Photo preview"
            />
            <FaceEffectOverlay landmarks={landmarks} rect={rect} effect={effect} showMesh={showMesh} opacity={opacity} />
          </>
        ) : null}
      </View>
    </View>
  );
}

const styles = StyleSheet.create({
  stage: {
    height: 360,
    backgroundColor: colors.cameraOff,
    overflow: "hidden",
    borderWidth: 1,
    borderColor: colors.border,
  },
  rounded: { borderRadius: radius.lg },
  image: { position: "absolute" },
});
