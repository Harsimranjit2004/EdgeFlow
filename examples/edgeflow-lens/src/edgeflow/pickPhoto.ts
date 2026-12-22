// Photo picking helpers. The library picker and the system camera UI are
// platform-native capture surfaces; they do not carry any EdgeFlow inference.
// Photos are referenced by local URI and are never uploaded.
import * as ImagePicker from "expo-image-picker";

export interface PickedPhoto {
  uri: string;
  width: number;
  height: number;
}

export type PickOutcome =
  | { status: "picked"; photo: PickedPhoto }
  | { status: "cancelled" }
  | { status: "denied"; message: string };

export async function pickFromLibrary(): Promise<PickOutcome> {
  const permission = await ImagePicker.requestMediaLibraryPermissionsAsync();
  if (!permission.granted) {
    return {
      status: "denied",
      message: "Photo library access is off. Enable it in Settings to choose a photo — nothing is uploaded.",
    };
  }
  const result = await ImagePicker.launchImageLibraryAsync({
    mediaTypes: ["images"],
    allowsMultipleSelection: false,
    quality: 1,
  });
  if (result.canceled || result.assets.length === 0) return { status: "cancelled" };
  const asset = result.assets[0];
  return { status: "picked", photo: { uri: asset.uri, width: asset.width, height: asset.height } };
}

export async function takePhoto(): Promise<PickOutcome> {
  const permission = await ImagePicker.requestCameraPermissionsAsync();
  if (!permission.granted) {
    return {
      status: "denied",
      message: "Camera access is off. Enable it in Settings to take a photo for analysis.",
    };
  }
  const result = await ImagePicker.launchCameraAsync({
    mediaTypes: ["images"],
    quality: 1,
    cameraType: ImagePicker.CameraType.front,
  });
  if (result.canceled || result.assets.length === 0) return { status: "cancelled" };
  const asset = result.assets[0];
  return { status: "picked", photo: { uri: asset.uri, width: asset.width, height: asset.height } };
}
