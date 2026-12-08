// Bevelsmith: keeps a Canvas pixel-sharp. Put it on a Canvas that has a CanvasScaler.
// It sets the scaler to Constant Pixel Size and picks the biggest WHOLE number scale that still shows the whole
// reference screen, so one kit pixel is always a whole number of screen pixels (no blurry or uneven pixels). Only a window
// smaller than the reference screen gets a fractional scale below 1x (shrinkToFit), so nothing runs off the screen.
#if BEVELSMITH_UGUI
using UnityEngine;
using UnityEngine.UI;

namespace Bevelsmith
{
    [ExecuteAlways]
    [RequireComponent(typeof(Canvas), typeof(CanvasScaler))]
    public class BevelsmithPixelScaler : MonoBehaviour
    {
        [Tooltip("The size of the kit's sample screen in canvas pixels (the kit is designed for this size). Filled in from the kit when you add the component; right-click > Match the kit under this Canvas to fill it in again.")]
        public int referenceWidth = 768;
        public int referenceHeight = 432;
        [Tooltip("When the window is smaller than the reference screen even at 1x, shrink the UI to fit (pixels may be slightly uneven) instead of letting it run off the screen.")]
        public bool shrinkToFit = true;

        [Tooltip("The working screens' UI size: 0 = Auto (the largest whole scale that fits), n = at most n times. Canvases of the 1.2 kit leave it at 0.")]
        public int uiScale = 0;

        /// <summary>Tests set this to a fixed screen size (zero = unused). It wins over the real screen and over a camera's render texture.</summary>
        public static Vector2Int TestScreenSize;

        /// <summary>The working screens' UI size setting while they run (-1 = not running). A scaler that enables in Play mode
        /// takes it, so canvases loaded later (the main menu after Quit to menu, a game scene's canvas) get the player's pick.</summary>
        public static int SettingsUiScale = -1;

        // Unity 6 can enter Play mode without reloading scripts: forget the last session's setting.
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.SubsystemRegistration)]
        static void ResetStatics() { SettingsUiScale = -1; }

        int lastW, lastH, lastUi, lastRefW, lastRefH;
        bool lastShrink, dirty;

        void OnEnable()
        {
            if (Application.isPlaying && SettingsUiScale >= 0) uiScale = SettingsUiScale;
            Apply(true);
        }

#if UNITY_EDITOR
        // Added by hand in the editor: take the reference size from the kit instead of the 2x default above. Every kit
        // writes its screen size (the sample screen at its export scale) into Sprites/bevelsmith_slices.json. First choice:
        // the kit whose sprites are already used under this Canvas; else, when every kit in the project has the same
        // size, that size. Several kits at different scales and nothing under the Canvas yet: the values stay as they are
        // (use the context menu below once a kit prefab is under the Canvas).
        [System.Serializable] class KitScreen { public int width, height; }
        [System.Serializable] class KitFile { public string kit; public int scale; public KitScreen screen; }
        const string SliceFile = "bevelsmith_slices.json";

        void Reset()
        {
            if (Application.isPlaying) return;
            MatchKit(false);
        }

        [ContextMenu("Match the kit under this Canvas")]
        void MatchKitFromMenu() { MatchKit(true); }

        void MatchKit(bool report)
        {
            var size = KitSizeUnder(transform) ?? ProjectKitSize();
            if (size == null)
            {
                if (report) Debug.LogWarning("Bevelsmith Pixel Scaler: no Bevelsmith kit sprite under this Canvas, and the project's kits have different sizes. Put a kit prefab under the Canvas and try again, or type the size from the kit's README.", this);
                return;
            }
            if (report) UnityEditor.Undo.RecordObject(this, "Match Bevelsmith kit");
            referenceWidth = size.Value.x;
            referenceHeight = size.Value.y;
            if (report) Debug.Log($"Bevelsmith Pixel Scaler: reference size {referenceWidth} x {referenceHeight}.", this);
            Apply(true);
        }

        /// <summary>The screen size of the kit that owns the first Bevelsmith sprite under `root`, or null.</summary>
        public static Vector2Int? KitSizeUnder(Transform root)
        {
            foreach (var img in root.GetComponentsInChildren<Image>(true))
            {
                if (img.sprite == null) continue;
                var path = UnityEditor.AssetDatabase.GetAssetPath(img.sprite);
                if (string.IsNullOrEmpty(path)) continue;
                // Sprites, Bars, Slots, Prompts and Items all sit one folder below the kit folder.
                var folder = System.IO.Path.GetDirectoryName(path);
                if (string.IsNullOrEmpty(folder) || !System.IO.File.Exists(System.IO.Path.Combine(folder, SliceFile))) continue;
                var kitDir = System.IO.Path.GetDirectoryName(folder);
                var size = ReadSize(System.IO.Path.Combine(kitDir ?? "", "Sprites", SliceFile));
                if (size != null) return size;
            }
            return null;
        }

        /// <summary>The kits' screen size when every kit in the project has the same one, else null.</summary>
        public static Vector2Int? ProjectKitSize()
        {
            Vector2Int? found = null;
            foreach (var guid in UnityEditor.AssetDatabase.FindAssets("bevelsmith_slices"))
            {
                var path = UnityEditor.AssetDatabase.GUIDToAssetPath(guid);
                if (System.IO.Path.GetFileName(path) != SliceFile) continue;
                var size = ReadSize(path);
                if (size == null) continue; // only the Sprites file carries the screen size
                if (found != null && found.Value != size.Value) return null;
                found = size;
            }
            return found;
        }

        static Vector2Int? ReadSize(string path)
        {
            try
            {
                if (!System.IO.File.Exists(path)) return null;
                var k = JsonUtility.FromJson<KitFile>(System.IO.File.ReadAllText(path));
                if (k == null || k.screen == null || k.screen.width < 1 || k.screen.height < 1) return null;
                return new Vector2Int(k.screen.width, k.screen.height);
            }
            catch (System.Exception) { return null; }
        }
#endif
        void Update() { Apply(false); }

        System.Collections.IEnumerator Start()
        {
            if (!Application.isPlaying) yield break;
            // Unity 6 enters Play mode without reloading scripts. In the editor session that imported the kit, uGUI then
            // sometimes skips the first layout pass of a whole layout group (seen on the sample scene's right column: its
            // panel drawn half off-place). Asking once for a fresh layout of everything under this Canvas, one frame
            // after loading, puts it right; when nothing was skipped, it changes nothing.
            yield return null;
            foreach (Transform child in transform)
                if (child is RectTransform rt) LayoutRebuilder.MarkLayoutForRebuild(rt);
        }

        /// <summary>The whole-number scale for a window of this size (at least 1).</summary>
        public static int ScaleFor(int screenW, int screenH, int refW, int refH)
        {
            if (refW < 1 || refH < 1) return 1;
            return Mathf.Max(1, Mathf.FloorToInt(Mathf.Min((float)screenW / refW, (float)screenH / refH)));
        }

        /// <summary>The largest whole scale that fits (used by the UI size setting).</summary>
        public static int MaxScale(int screenW, int screenH, int refW, int refH) { return ScaleFor(screenW, screenH, refW, refH); }

        /// <summary>The screen size this canvas is drawn on: the test override, else the render texture of a Screen Space Camera, else the screen.</summary>
        Vector2Int ScreenSize()
        {
            if (TestScreenSize.x > 0 && TestScreenSize.y > 0) return TestScreenSize;
            var canvas = GetComponent<Canvas>();
            if (canvas != null && canvas.renderMode == RenderMode.ScreenSpaceCamera && canvas.worldCamera != null && canvas.worldCamera.targetTexture != null)
                return new Vector2Int(canvas.worldCamera.targetTexture.width, canvas.worldCamera.targetTexture.height);
            return new Vector2Int(Screen.width, Screen.height);
        }

        /// <summary>Like ScaleFor, but below 1x (a window smaller than the reference screen) it returns the fraction that fits.</summary>
        public static float FitScaleFor(int screenW, int screenH, int refW, int refH)
        {
            if (refW < 1 || refH < 1 || screenW < 1 || screenH < 1) return 1;
            float fit = Mathf.Min((float)screenW / refW, (float)screenH / refH);
            return fit >= 1 ? Mathf.Floor(fit) : fit;
        }

        // An Inspector or builder edit of the fields: apply on the next Update (changing the CanvasScaler inside OnValidate
        // itself can make Unity warn about messages sent during OnValidate).
        void OnValidate() { dirty = true; }

        void Apply(bool force)
        {
            var size = ScreenSize();
            if (!force && !dirty && size.x == lastW && size.y == lastH && uiScale == lastUi
                && referenceWidth == lastRefW && referenceHeight == lastRefH && shrinkToFit == lastShrink) return;
            dirty = false;
            lastW = size.x;
            lastH = size.y;
            lastUi = uiScale;
            lastRefW = referenceWidth;
            lastRefH = referenceHeight;
            lastShrink = shrinkToFit;
            var scaler = GetComponent<CanvasScaler>();
            scaler.uiScaleMode = CanvasScaler.ScaleMode.ConstantPixelSize;
            float scale = shrinkToFit ? FitScaleFor(size.x, size.y, referenceWidth, referenceHeight) : ScaleFor(size.x, size.y, referenceWidth, referenceHeight);
            if (uiScale > 0 && scale >= 1f) scale = Mathf.Min(uiScale, scale);
            scaler.scaleFactor = scale;
            // The dither shader (Bevelsmith/Dither) reads each canvas's scale itself, so no shader global is set here:
            // one global could only hold the scale of the canvas that applied last.
        }
    }
}
#endif
