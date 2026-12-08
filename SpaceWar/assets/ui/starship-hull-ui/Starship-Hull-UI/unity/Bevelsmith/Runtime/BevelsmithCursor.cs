// Bevelsmith: sets the kit's mouse cursor while this component is enabled (optional).
// It shows `cursor` normally, `hover` (the kit's hand) while the mouse is over a clickable control and `pressed` while
// one is held down. Controls count as clickable when they have a BevelsmithCursorTarget (every prefab control has one).
// The cursor PNGs are imported as cursors by BevelsmithImporter.
using UnityEngine;

namespace Bevelsmith
{
    public class BevelsmithCursor : MonoBehaviour
    {
        [Tooltip("The normal cursor (cursor_normal).")]
        public Texture2D cursor;
        [Tooltip("Click point of the normal cursor, in kit pixels.")]
        public Vector2 hotspot;
        [Tooltip("Shown over clickable controls (cursor_hover). Empty = keep the normal cursor.")]
        public Texture2D hover;
        public Vector2 hoverHotspot;
        [Tooltip("Shown while a control is held down (cursor_pressed). Empty = use the hover cursor.")]
        public Texture2D pressed;
        public Vector2 pressedHotspot;
        [Tooltip("Draw the cursor in software so OS display scaling does not blur or resize it.")]
        public bool crisp = true;
        [Tooltip("Integer cursor scale (0 follows the Canvas scale factor, at least 1).")]
        public int scale = 0;

        /// <summary>Set by BevelsmithCursorTarget: the pointer is over a clickable control.</summary>
        public static bool PointerOverControl;
        /// <summary>Set by BevelsmithCursorTarget: a clickable control is held down.</summary>
        public static bool PointerPressed;

        Texture2D generated;
        int appliedScale;
        Texture2D appliedSource;
        bool warnedUnreadable;

        // Unity 6 can enter Play mode without reloading scripts: clear the last session's pointer state.
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.SubsystemRegistration)]
        static void ResetStatics() { PointerOverControl = false; PointerPressed = false; }

        void OnEnable()
        {
            appliedSource = null;
            if (cursor != null) Apply(CurrentScale());
        }

        void LateUpdate()
        {
            if (cursor == null)
            {
                if (generated != null || appliedSource != null)
                {
                    Cursor.SetCursor(null, Vector2.zero, CursorMode.Auto);
                    ReleaseGenerated();
                    appliedScale = 0;
                    appliedSource = null;
                }
                return;
            }
            int s = CurrentScale();
            Vector2 spot;
            // Cheap reference and int compares: the copy is only rebuilt when the state or the UI scale changes.
            if (s != appliedScale || StateTexture(out spot) != appliedSource) Apply(s);
        }

        void OnDisable()
        {
            Cursor.SetCursor(null, Vector2.zero, CursorMode.Auto);
            ReleaseGenerated();
            appliedScale = 0;
            appliedSource = null;
        }

        void OnDestroy()
        {
            ReleaseGenerated();
        }

        /// <summary>Whole-number cursor scale (at least 1) from a Canvas scale factor or an explicit override.</summary>
        public static int EffectiveScale(float canvasScaleFactor, int fixedScale)
        {
            return fixedScale > 0 ? fixedScale : Mathf.Max(1, Mathf.RoundToInt(canvasScaleFactor));
        }

        /// <summary>Nearest-neighbour scaled RGBA32 copy of a readable texture.</summary>
        public static Texture2D ScaledCopy(Texture2D src, int s)
        {
            if (src == null) return null;
            s = Mathf.Max(1, s);
            Color32[] srcPixels = src.GetPixels32();
            int w = src.width, h = src.height;
            int dw = w * s, dh = h * s;
            var dstPixels = new Color32[dw * dh];
            for (int y = 0; y < h; y++)
            {
                int srcRow = y * w;
                for (int sy = 0; sy < s; sy++)
                {
                    int dstRow = (y * s + sy) * dw;
                    for (int x = 0; x < w; x++)
                    {
                        Color32 c = srcPixels[srcRow + x];
                        int dstX = dstRow + x * s;
                        for (int sx = 0; sx < s; sx++) dstPixels[dstX + sx] = c;
                    }
                }
            }
            var dst = new Texture2D(dw, dh, TextureFormat.RGBA32, false) { filterMode = FilterMode.Point };
            dst.SetPixels32(dstPixels);
            dst.Apply(false, false);
            return dst;
        }

        /// <summary>The texture (and its click point) for the current pointer state, falling back to the normal cursor.</summary>
        public Texture2D StateTexture(out Vector2 spot)
        {
            if (PointerPressed && pressed != null) { spot = pressedHotspot; return pressed; }
            if ((PointerPressed || PointerOverControl) && hover != null) { spot = hoverHotspot; return hover; }
            spot = hotspot;
            return cursor;
        }

        int CurrentScale()
        {
            if (scale > 0) return scale;
            Canvas canvas = GetComponentInParent<Canvas>();
            return EffectiveScale(canvas != null ? canvas.scaleFactor : 1f, scale);
        }

        void Apply(int s)
        {
            Vector2 spot;
            Texture2D src = StateTexture(out spot);
            Texture2D next;
            int usedScale = s;
            try
            {
                next = ScaledCopy(src, s);
            }
            catch (UnityException)
            {
                // Unreadable source textures cannot be copied on CPU, so fall back once without spamming the console.
                if (!warnedUnreadable)
                {
                    warnedUnreadable = true;
                    Debug.LogWarning("BevelsmithCursor: cursor texture '" + src.name + "' is not readable, using the unscaled cursor.", this);
                }
                next = src;
                usedScale = 1;
            }
            Cursor.SetCursor(next, spot * usedScale, crisp ? CursorMode.ForceSoftware : CursorMode.Auto);
            ReleaseGenerated();
            generated = next != src ? next : null;
            appliedScale = s;
            appliedSource = src;
        }

        void ReleaseGenerated()
        {
            if (generated == null) return;
            if (Application.isPlaying) Destroy(generated);
            else DestroyImmediate(generated);
            generated = null;
        }
    }
}
