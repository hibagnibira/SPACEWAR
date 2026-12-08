// Bevelsmith prefab and sample scene builder (Editor only). Keep it in an Editor folder.
//
// What it makes, inside Assets/Bevelsmith/<Kit>/ :
//   Font/<Kit> Pixel Font.asset   a TextMeshPro font built from the kit's bitmap font (font.fnt + font.png)
//   Prefabs/*.prefab              Window, Panel, Button, Slider, Toggle, ... (uGUI + TextMeshPro)
//   <Kit> Sample.unity            a scene that shows every prefab on a Canvas
//
// It runs by itself ONCE per kit, after the kit's bevelsmith_slices.json is imported and only when the kit has no
// Prefabs folder yet (so your edited prefabs are never overwritten). The menu item
// Tools > Bevelsmith > Build prefabs and sample scene rebuilds every kit on purpose.
//
// Needs uGUI and TextMeshPro. Without them this file compiles to a small stub that logs one message.
#if BEVELSMITH_UGUI && BEVELSMITH_TMP
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using TMPro;
using UnityEditor;
using UnityEditor.SceneManagement;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.SceneManagement;
using UnityEngine.UI;
#if BEVELSMITH_INPUTSYSTEM && ENABLE_INPUT_SYSTEM
using UnityEngine.InputSystem.UI;
#endif

namespace Bevelsmith
{
    public static partial class BevelsmithBuilder
    {
        // The working screens (1.3) hook in here. Their editor code is its own assembly (in the Screens folder, Bevelsmith.Screens.Editor), which
        // only the full version's kits ship; it is found by name, so this folder is the same in every kit (demo and pack kits
        // included) and importing one of those after a full kit leaves the screens builder working.
        static void CallScreens(string method, string kitDir)
        {
            Type hooks = Type.GetType("Bevelsmith.BevelsmithScreensHooks, Bevelsmith.Screens.Editor");
            System.Reflection.MethodInfo m = hooks == null ? null : hooks.GetMethod(method, new[] { typeof(string) });
            if (m == null) return;
            try { m.Invoke(null, new object[] { kitDir }); }
            catch (System.Reflection.TargetInvocationException e) { Debug.LogException(e.InnerException ?? e); }
        }
        static void BuildScreensAfterPrefabs(string kitDir) { CallScreens("AfterPrefabs", kitDir); }
        static void BuildMissingScreens(string kitDir) { CallScreens("Missing", kitDir); }
        /// <summary>Builds the working screens of a kit whose prefabs exist, if the kit has screens and they are missing.</summary>
        public static void ScreensForExistingKit(string kitDir) { BuildMissingScreens(kitDir); }

        public const string Root = "Assets/Bevelsmith";
        public const string SliceFile = "bevelsmith_slices.json";

        [Serializable] class BPiece { public string name; public int left, top, right, bottom; public bool tiled; }
        [Serializable] class BCursor { public string name; public int x, y; }
        [Serializable] class BScreen { public int width = 768, height = 432; }
        [Serializable] class BFont { public string fnt, png; public int size = 7, lineHeight = 12; }
        [Serializable] class BColors { public string text = "#ffffffff", textHover = "#ffffffff", textPressed = "#ffffffff", textDisabled = "#888888ff", label = "#ffffffff";
            // Format 2 additions: the text colour picked against each surface's own art. Empty in older files: those fall back to label.
            public string tabSelected = "", tabUnselected = "", tabHover = "", tabDisabled = "", tooltip = "", inset = "", insetPlaceholder = "";
        }
        [Serializable]
        class BKit
        {
            public int format;
            public string kit;
            public float pixelsPerUnit = 100;
            public int scale = 1;
            public BScreen screen = new BScreen();
            public BFont font = new BFont();
            public BColors colors = new BColors();
            // How much lower the non-selected tabs are drawn (canvas units; 0 in files from before 1.3): their label moves down half of it.
            public float tabDrop;
            // Where the editor puts a tab label's capitals, canvas units below the tab's top: [selected, others] (missing before 1.3).
            public float[] tabLabelTop;
            public BPiece[] pieces;
            public BCursor[] cursors;
        }

        /// <summary>Everything one kit build needs.</summary>
        sealed class Ctx
        {
            public BKit kit;
            public string dir;          // Assets/Bevelsmith/<Kit>
            public string kitName;
            public int u;               // kit scale: one 1x pixel = u canvas pixels
            public TMP_FontAsset font;  // null: TextMeshPro's default font
            public Color text, textLabel;
            public Color textTabSelected, textTabUnselected, textTabHover, textTabDisabled, textTooltip, textInset, textInsetPlaceholder;
            public bool hasTabColors;
            public Dictionary<string, BPiece> pieces = new Dictionary<string, BPiece>();
            public Dictionary<string, Sprite> sprites = new Dictionary<string, Sprite>();
        }

        static bool building;

        // ------------------------------------------------------------------ entry points

        [MenuItem("Tools/Bevelsmith/Build prefabs and sample scene")]
        public static void BuildAllFromMenu() { BuildAll(); }

        /// <summary>Rebuilds every kit under Assets/Bevelsmith (overwrites the generated files). Returns the number built.</summary>
        public static int BuildAll()
        {
            int built = 0;
            List<string> kits = FindKits();
            foreach (string dir in kits) if (BuildKit(dir)) built++;
            // A kit can also be "not built yet" because the build waits for TMP Essential Resources (it retries by itself).
            if (kits.Count == 0) Debug.Log("Bevelsmith: no UI kit found under " + Root + ".");
            return built;
        }

        public static List<string> FindKits()
        {
            var kits = new List<string>();
            if (!Directory.Exists(Root)) return kits;
            foreach (string d in Directory.GetDirectories(Root))
                if (File.Exists(Path.Combine(d, "Sprites", SliceFile))) kits.Add(d.Replace('\\', '/'));
            kits.Sort(StringComparer.Ordinal);
            return kits;
        }

        /// <summary>Builds the font, prefabs and sample scene of one kit folder (Assets/Bevelsmith/&lt;Kit&gt;). Overwrites them.</summary>
        public static bool BuildKit(string kitDir) { return BuildKit(kitDir, 0); }

        static bool BuildKit(string kitDir, int attempt)
        {
            if (building) return false;
            if (!EnsureTmpEssentials())
            {
                if (attempt < 100) EditorApplication.delayCall += () => BuildKit(kitDir, attempt + 1);
                else Debug.Log("Bevelsmith: TextMeshPro Essential Resources could not be imported. Use Window > TextMeshPro > Import TMP Essential Resources, then Tools > Bevelsmith > Build prefabs and sample scene.");
                return false;
            }
            building = true;
            try
            {
                Ctx c = Load(kitDir);
                if (c == null) return false;
                c.font = BuildFont(c);
                BuildPrefabs(c);
                BuildScene(c);
                AssetDatabase.SaveAssets();
                AssetDatabase.Refresh();
                Debug.Log("Bevelsmith: built the prefabs and sample scene for " + c.kitName + " in " + c.dir + ".");
                // The working screens (1.3) are built right after, from the prefabs just made (full version kits only).
                BuildScreensAfterPrefabs(c.dir);
                return true;
            }
            finally { building = false; }
        }

        /// <summary>
        /// A new project has no TextMeshPro shaders or settings until "TMP Essential Resources" are imported (Unity
        /// normally asks in a window). Without them every TMP text throws, so the builder imports them without asking.
        /// </summary>
        public static bool EnsureTmpEssentials()
        {
            if (Shader.Find("TextMeshPro/Bitmap") != null && AssetDatabase.FindAssets("t:TMP_Settings").Length > 0) return true;
            // The import is queued by Unity and finishes after the current editor tick, so callers try again later.
            TMP_PackageResourceImporter.ImportResources(true, false, false);
            return false;
        }

        // ------------------------------------------------------------------ loading

        static Color Hex(string hex)
        {
            Color col;
            return ColorUtility.TryParseHtmlString(hex, out col) ? col : Color.white;
        }

        /// <summary>A colour from the kit's json, or `fallback` when the (older) file does not have it.</summary>
        static Color Pick(string hex, Color fallback)
        {
            return string.IsNullOrEmpty(hex) ? fallback : Hex(hex);
        }

        static Ctx Load(string kitDir)
        {
            string json = kitDir + "/Sprites/" + SliceFile;
            if (!File.Exists(json)) return null;
            var kit = JsonUtility.FromJson<BKit>(File.ReadAllText(json));
            if (kit == null || kit.pieces == null) { Debug.LogWarning("Bevelsmith: cannot read " + json); return null; }
            var c = new Ctx { kit = kit, dir = kitDir, kitName = Path.GetFileName(kitDir), u = Mathf.Max(1, kit.scale) };
            c.text = Hex(kit.colors.text);
            c.textLabel = Hex(kit.colors.label);
            BColors kc = kit.colors;
            c.hasTabColors = !string.IsNullOrEmpty(kc.tabSelected);
            c.textTabSelected = Pick(kc.tabSelected, c.textLabel);
            c.textTabUnselected = Pick(kc.tabUnselected, c.textLabel);
            c.textTabHover = Pick(kc.tabHover, c.textLabel);
            c.textTabDisabled = Pick(kc.tabDisabled, new Color(c.textLabel.r, c.textLabel.g, c.textLabel.b, 0.5f));
            c.textTooltip = Pick(kc.tooltip, c.textLabel);
            c.textInset = Pick(kc.inset, c.textLabel);
            c.textInsetPlaceholder = Pick(kc.insetPlaceholder, new Color(c.textInset.r, c.textInset.g, c.textInset.b, 0.5f));
            foreach (BPiece p in kit.pieces) c.pieces[p.name] = p;
            foreach (string guid in AssetDatabase.FindAssets("t:Sprite", new[] { kitDir + "/Sprites" }))
            {
                string path = AssetDatabase.GUIDToAssetPath(guid);
                var s = AssetDatabase.LoadAssetAtPath<Sprite>(path);
                if (s != null) c.sprites[Path.GetFileNameWithoutExtension(path)] = s;
            }
            return c;
        }

        /// <summary>True when every sprite exists and has its 9-slice border (the importer may run after the json).</summary>
        public static bool AreSpritesReady(string kitDir)
        {
            string json = kitDir + "/Sprites/" + SliceFile;
            if (!File.Exists(json)) return false;
            var kit = JsonUtility.FromJson<BKit>(File.ReadAllText(json));
            if (kit == null || kit.pieces == null) return false;
            if (!string.IsNullOrEmpty(kit.font.png) && !File.Exists(kitDir + "/Font/font.png")) return false;
            foreach (BPiece p in kit.pieces)
            {
                var s = AssetDatabase.LoadAssetAtPath<Sprite>(kitDir + "/Sprites/" + p.name + ".png");
                if (s == null) return false;
                if (p.left + p.top + p.right + p.bottom > 0 && s.border == Vector4.zero) return false;
            }
            return true;
        }

        // ------------------------------------------------------------------ TextMeshPro pixel font
        //
        // TMP can only make font assets from a TrueType/OpenType font by script; there is no public bitmap-font import.
        // What works in Unity 6.3 (found by experiment, see BuildFont): create an empty TMP_FontAsset, then fill its
        // serialized fields through SerializedObject (the face info, glyph and character tables are internal setters
        // but plain serialized data), point its atlas at the kit's font.png (used as is, Point filter, uncompressed),
        // make a material from the "Bevelsmith/Pixel Text" shader (TMP's Bitmap shader as fallback), and call ReadFontAssetDefinition() so the lookup
        // tables are rebuilt. The atlas is static ("Static" population mode) and RASTER rendered, so nothing is ever
        // re-rasterised or smoothed.

        sealed class FntChar { public int id, x, y, w, h, xo, yo, adv; }

        static Dictionary<string, int> Fields(string line)
        {
            var d = new Dictionary<string, int>();
            foreach (string part in line.Split(new[] { ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries))
            {
                int eq = part.IndexOf('=');
                if (eq <= 0) continue;
                int v;
                if (int.TryParse(part.Substring(eq + 1), NumberStyles.Integer, CultureInfo.InvariantCulture, out v)) d[part.Substring(0, eq)] = v;
            }
            return d;
        }

        static void SetInt(SerializedObject so, string path, int v)
        {
            SerializedProperty p = so.FindProperty(path);
            if (p == null) throw new InvalidOperationException("TMP_FontAsset has no field " + path);
            p.intValue = v;
        }

        static void SetFloat(SerializedObject so, string path, float v)
        {
            SerializedProperty p = so.FindProperty(path);
            if (p == null) throw new InvalidOperationException("TMP_FontAsset has no field " + path);
            p.floatValue = v;
        }

        static TMP_FontAsset BuildFont(Ctx c)
        {
            string fontDir = c.dir + "/Font";
            string fntPath = fontDir + "/font.fnt", pngPath = fontDir + "/font.png";
            if (!File.Exists(fntPath) || !File.Exists(pngPath))
            {
                Debug.Log("Bevelsmith: " + c.kitName + " has no Font folder; its text uses TextMeshPro's default font.");
                return null;
            }
            string assetPath = fontDir + "/" + c.kitName + " Pixel Font.asset";
            bool created = false;
            try
            {
                // Atlas texture: a plain texture, Point filter, no compression, no mipmaps.
                var ti = (TextureImporter)AssetImporter.GetAtPath(pngPath);
                if (ti != null && (ti.textureType != TextureImporterType.Default || ti.filterMode != FilterMode.Point || ti.mipmapEnabled
                    || ti.textureCompression != TextureImporterCompression.Uncompressed || !ti.isReadable || ti.npotScale != TextureImporterNPOTScale.None))
                {
                    ti.textureType = TextureImporterType.Default;
                    ti.textureShape = TextureImporterShape.Texture2D;
                    ti.alphaSource = TextureImporterAlphaSource.FromInput;
                    ti.alphaIsTransparency = false;
                    ti.sRGBTexture = true;
                    ti.filterMode = FilterMode.Point;
                    ti.mipmapEnabled = false;
                    ti.textureCompression = TextureImporterCompression.Uncompressed;
                    ti.npotScale = TextureImporterNPOTScale.None;
                    ti.isReadable = true;
                    ti.wrapMode = TextureWrapMode.Clamp;
                    ti.maxTextureSize = 8192;
                    ti.SaveAndReimport();
                }
                var atlas = AssetDatabase.LoadAssetAtPath<Texture2D>(pngPath);

                // Parse the BMFont text file.
                int size = c.kit.font.size, lineHeight = c.kit.font.lineHeight, baseLine = lineHeight;
                var chars = new List<FntChar>();
                foreach (string raw in File.ReadAllLines(fntPath))
                {
                    string line = raw.Trim();
                    if (line.StartsWith("info ")) { Dictionary<string, int> f = Fields(line); if (f.ContainsKey("size")) size = Mathf.Abs(f["size"]); }
                    else if (line.StartsWith("common ")) { Dictionary<string, int> f = Fields(line); if (f.ContainsKey("lineHeight")) lineHeight = f["lineHeight"]; if (f.ContainsKey("base")) baseLine = f["base"]; }
                    else if (line.StartsWith("char "))
                    {
                        Dictionary<string, int> f = Fields(line);
                        chars.Add(new FntChar { id = f["id"], x = f["x"], y = f["y"], w = f["width"], h = f["height"], xo = f["xoffset"], yo = f["yoffset"], adv = f["xadvance"] });
                    }
                }
                if (chars.Count == 0) throw new InvalidOperationException("font.fnt has no characters");

                // Bevelsmith's own shader snaps to the real pixel grid; TMP's bitmap shader snaps to the screen centre and
                // garbles text when the window width or height is odd. TMP's shaders are only a fallback.
                Shader shader = Shader.Find("Bevelsmith/Pixel Text");
                if (shader == null) shader = Shader.Find("TextMeshPro/Bitmap");
                if (shader == null) shader = Shader.Find("TextMeshPro/Mobile/Bitmap");
                if (shader == null) throw new InvalidOperationException("TextMeshPro's bitmap shader was not found (import TMP Essential Resources)");

                var fa = AssetDatabase.LoadAssetAtPath<TMP_FontAsset>(assetPath);
                if (fa != null)
                {
                    // Reuse an existing font asset so its GUID stays intact for the user's own TMP texts.
                    foreach (UnityEngine.Object sub in AssetDatabase.LoadAllAssetsAtPath(assetPath))
                    {
                        if (sub == null || sub == fa) continue;
                        AssetDatabase.RemoveObjectFromAsset(sub);
                        UnityEngine.Object.DestroyImmediate(sub, true);
                    }
                }
                else
                {
                    AssetDatabase.DeleteAsset(assetPath);
                    fa = ScriptableObject.CreateInstance<TMP_FontAsset>();
                    fa.name = c.kitName + " Pixel Font";
                    AssetDatabase.CreateAsset(fa, assetPath);
                    created = true;
                }

                var mat = new Material(shader) { name = fa.name + " Material" };
                mat.SetTexture("_MainTex", atlas);
                AssetDatabase.AddObjectToAsset(mat, fa);

                var so = new SerializedObject(fa);
                // Found by experiment: without a version string TMP treats the asset as a pre-2018 legacy font and, as soon
                // as it has a material (on the next load), "upgrades" it from the empty legacy data, wiping the face info,
                // atlas and tables. "1.1.0" is the current format.
                so.FindProperty("m_Version").stringValue = "1.1.0";
                SetInt(so, "m_AtlasPopulationMode", 0); // Static
                SetInt(so, "m_AtlasWidth", atlas.width);
                SetInt(so, "m_AtlasHeight", atlas.height);
                SetInt(so, "m_AtlasPadding", 0);
                SetInt(so, "m_AtlasRenderMode", (int)UnityEngine.TextCore.LowLevel.GlyphRenderMode.RASTER);
                so.FindProperty("m_FaceInfo.m_FamilyName").stringValue = c.kitName;
                so.FindProperty("m_FaceInfo.m_StyleName").stringValue = "Regular";
                SetFloat(so, "m_FaceInfo.m_PointSize", size);
                SetFloat(so, "m_FaceInfo.m_Scale", 1);
                SetInt(so, "m_FaceInfo.m_UnitsPerEM", size);
                SetFloat(so, "m_FaceInfo.m_LineHeight", lineHeight);
                SetFloat(so, "m_FaceInfo.m_AscentLine", baseLine);
                SetFloat(so, "m_FaceInfo.m_CapLine", size);
                SetFloat(so, "m_FaceInfo.m_MeanLine", size);
                SetFloat(so, "m_FaceInfo.m_Baseline", 0);
                SetFloat(so, "m_FaceInfo.m_DescentLine", -(lineHeight - baseLine));
                SetFloat(so, "m_FaceInfo.m_TabWidth", size);
                SerializedProperty atlases = so.FindProperty("m_AtlasTextures");
                atlases.arraySize = 1;
                atlases.GetArrayElementAtIndex(0).objectReferenceValue = atlas;
                so.FindProperty("m_Material").objectReferenceValue = mat;

                // One glyph per distinct atlas rectangle (ALL CAPS fonts reuse a capital's image for lowercase).
                var glyphIndex = new Dictionary<string, int>();
                var glyphs = new List<FntChar>();
                var charGlyph = new List<int>();
                foreach (FntChar ch in chars)
                {
                    string key = ch.x + "," + ch.y + "," + ch.w + "," + ch.h + "," + ch.xo + "," + ch.yo + "," + ch.adv;
                    int gi;
                    if (!glyphIndex.TryGetValue(key, out gi)) { gi = glyphs.Count; glyphIndex[key] = gi; glyphs.Add(ch); }
                    charGlyph.Add(gi);
                }
                SerializedProperty gt = so.FindProperty("m_GlyphTable");
                gt.arraySize = glyphs.Count;
                for (int i = 0; i < glyphs.Count; i++)
                {
                    FntChar g = glyphs[i];
                    SerializedProperty e = gt.GetArrayElementAtIndex(i);
                    e.FindPropertyRelative("m_Index").intValue = i;
                    SerializedProperty m = e.FindPropertyRelative("m_Metrics");
                    m.FindPropertyRelative("m_Width").floatValue = g.w;
                    m.FindPropertyRelative("m_Height").floatValue = g.h;
                    m.FindPropertyRelative("m_HorizontalBearingX").floatValue = g.xo;
                    m.FindPropertyRelative("m_HorizontalBearingY").floatValue = baseLine - g.yo; // above the baseline
                    m.FindPropertyRelative("m_HorizontalAdvance").floatValue = g.adv;
                    SerializedProperty r = e.FindPropertyRelative("m_GlyphRect");
                    r.FindPropertyRelative("m_X").intValue = g.x;
                    r.FindPropertyRelative("m_Y").intValue = atlas.height - g.y - g.h; // TMP's origin is bottom left
                    r.FindPropertyRelative("m_Width").intValue = g.w;
                    r.FindPropertyRelative("m_Height").intValue = g.h;
                    e.FindPropertyRelative("m_Scale").floatValue = 1;
                    e.FindPropertyRelative("m_AtlasIndex").intValue = 0;
                }
                SerializedProperty ct = so.FindProperty("m_CharacterTable");
                ct.arraySize = chars.Count;
                for (int i = 0; i < chars.Count; i++)
                {
                    SerializedProperty e = ct.GetArrayElementAtIndex(i);
                    e.FindPropertyRelative("m_ElementType").intValue = 1; // Character
                    e.FindPropertyRelative("m_Unicode").intValue = chars[i].id;
                    e.FindPropertyRelative("m_GlyphIndex").intValue = charGlyph[i];
                    e.FindPropertyRelative("m_Scale").floatValue = 1;
                }
                so.ApplyModifiedPropertiesWithoutUndo();
                fa.ReadFontAssetDefinition();
                EditorUtility.SetDirty(fa);
                EditorUtility.SetDirty(mat);
                AssetDatabase.SaveAssets();
                return fa;
            }
            catch (Exception e)
            {
                if (created)
                {
                    Debug.Log("Bevelsmith: could not make the pixel font for " + c.kitName + " (" + e.Message + "). Its text uses TextMeshPro's default font.");
                    AssetDatabase.DeleteAsset(assetPath);
                }
                else
                {
                    Debug.LogWarning("Bevelsmith: could not rebuild the pixel font for " + c.kitName + " (" + e.Message + "). Keeping the existing font asset.");
                }
                return null;
            }
        }

        // ------------------------------------------------------------------ small uGUI helpers (sizes in canvas pixels)

        static RectTransform NewRect(string name, Transform parent)
        {
            var go = new GameObject(name, typeof(RectTransform));
            go.transform.SetParent(parent, false);
            return (RectTransform)go.transform;
        }

        static void Stretch(RectTransform rt, float l = 0, float t = 0, float r = 0, float b = 0)
        {
            rt.anchorMin = Vector2.zero;
            rt.anchorMax = Vector2.one;
            rt.offsetMin = new Vector2(l, b);
            rt.offsetMax = new Vector2(-r, -t);
        }

        /// <summary>Places a rect from the parent's top left corner.</summary>
        static void Place(RectTransform rt, float x, float y, float w, float h)
        {
            rt.anchorMin = rt.anchorMax = rt.pivot = new Vector2(0, 1);
            rt.anchoredPosition = new Vector2(x, -y);
            rt.sizeDelta = new Vector2(w, h);
        }

        static Sprite Sp(Ctx c, string name)
        {
            Sprite s;
            if (!c.sprites.TryGetValue(name, out s)) throw new InvalidOperationException("kit " + c.kitName + " has no sprite " + name);
            return s;
        }

        static Vector2 Size(Ctx c, string name) { Sprite s = Sp(c, name); return new Vector2(s.rect.width, s.rect.height); }

        static Image Img(Ctx c, GameObject go, string sprite, bool raycast = true)
        {
            var img = go.GetComponent<Image>() ?? go.AddComponent<Image>();
            img.sprite = Sp(c, sprite);
            img.raycastTarget = raycast;
            BPiece p;
            if (c.pieces.TryGetValue(sprite, out p) && p.left + p.top + p.right + p.bottom > 0) img.type = p.tiled ? Image.Type.Tiled : Image.Type.Sliced;
            else img.type = Image.Type.Simple;
            if (img.type == Image.Type.Tiled) img.fillCenter = true;
            return img;
        }

        static Image ImgChild(Ctx c, Transform parent, string name, string sprite, bool raycast = true)
        {
            return Img(c, NewRect(name, parent).gameObject, sprite, raycast);
        }

        static TextMeshProUGUI Txt(Ctx c, Transform parent, string name, string text, Color color, TextAlignmentOptions align)
        {
            var go = NewRect(name, parent).gameObject;
            var t = go.AddComponent<TextMeshProUGUI>();
            if (c.font != null) t.font = c.font;
            t.text = text;
            t.fontSize = c.kit.font.size;
            t.enableAutoSizing = false;
            t.color = color;
            t.alignment = align;
            t.margin = Vector4.zero;
            t.richText = false;
            t.raycastTarget = false;
#if UNITY_2023_2_OR_NEWER
            t.textWrappingMode = TextWrappingModes.NoWrap;
#else
            t.enableWordWrapping = false;
#endif
            t.overflowMode = TextOverflowModes.Overflow;
            Stretch((RectTransform)go.transform);
            return t;
        }

        static void SpriteSwap(Ctx c, Selectable s, Graphic target, string highlighted, string pressed, string selected, string disabled)
        {
            s.targetGraphic = target;
            s.transition = Selectable.Transition.SpriteSwap;
            var st = new SpriteState();
            if (highlighted != null) st.highlightedSprite = Sp(c, highlighted);
            if (pressed != null) st.pressedSprite = Sp(c, pressed);
            if (selected != null) st.selectedSprite = Sp(c, selected);
            if (disabled != null) st.disabledSprite = Sp(c, disabled);
            s.spriteState = st;
        }

        static string Prefab(Ctx c, GameObject root, string name)
        {
            string path = c.dir + "/Prefabs/" + name + ".prefab";
            root.name = name;
            // Every clickable control gets the hover (hand) cursor. Text fields keep the normal cursor: a hand over a
            // place you type into reads as a button.
            foreach (Selectable s in root.GetComponentsInChildren<Selectable>(true))
                if (!(s is TMP_InputField) && !(s is InputField) && s.GetComponent<BevelsmithCursorTarget>() == null)
                    s.gameObject.AddComponent<BevelsmithCursorTarget>();
            PrefabUtility.SaveAsPrefabAsset(root, path);
            UnityEngine.Object.DestroyImmediate(root);
            return path;
        }

        static GameObject NewRoot(string name, float w, float h)
        {
            var go = new GameObject(name, typeof(RectTransform));
            ((RectTransform)go.transform).sizeDelta = new Vector2(w, h);
            return go;
        }

        // ------------------------------------------------------------------ the prefabs

        public static readonly string[] PrefabNames =
        {
            "Window", "Panel", "Button", "Slider", "Toggle", "Checkbox", "Radio Group", "Tabs", "Progress Bar",
            "Scrollbar", "Scroll View", "Input Field", "Dropdown", "Tooltip", "Inventory Slot", "Dialogue Box",
        };

        static void BuildPrefabs(Ctx c)
        {
            if (!Directory.Exists(c.dir + "/Prefabs")) AssetDatabase.CreateFolder(c.dir, "Prefabs");
            int u = c.u;
            MakeWindow(c, u); MakePanel(c, u); MakeButton(c, u); MakeSlider(c, u); MakeToggle(c, u); MakeCheckbox(c, u);
            MakeRadioGroup(c, u); MakeTabs(c, u); MakeProgress(c, u); MakeScrollbar(c, u); MakeScrollView(c, u);
            MakeInput(c, u); MakeDropdown(c, u); MakeTooltip(c, u); MakeSlot(c, u); MakeDialogue(c, u);
        }

        // ---- sizing helpers (round 2)

        /// <summary>Inner padding of a text box on a piece: its 9-slice margins plus 2 kit pixels on every side (left, top, right, bottom).</summary>
        static Vector4 Pad(Ctx c, string piece)
        {
            BPiece p;
            int u = c.u;
            if (c.pieces.TryGetValue(piece, out p)) return new Vector4(p.left + 2 * u, p.top + 2 * u, p.right + 2 * u, p.bottom + 2 * u);
            return new Vector4(4 * u, 4 * u, 4 * u, 4 * u);
        }

        /// <summary>Width of a text in canvas pixels from the font's advances (the same numbers TextMeshPro lays out with).</summary>
        static float TextWidth(Ctx c, string s)
        {
            float w = 0;
            foreach (char ch in s)
            {
                TMP_Character tc;
                if (c.font != null && c.font.characterLookupTable != null && c.font.characterLookupTable.TryGetValue((uint)ch, out tc) && tc.glyph != null)
                    w += tc.glyph.metrics.horizontalAdvance;
                else w += c.kit.font.size;
            }
            return w;
        }

        static void WrapText(TextMeshProUGUI t, bool wrap)
        {
#if UNITY_2023_2_OR_NEWER
            t.textWrappingMode = wrap ? TextWrappingModes.Normal : TextWrappingModes.NoWrap;
#else
            t.enableWordWrapping = wrap;
#endif
        }

        /// <summary>Text colours per state (round 2): normal / hover / pressed / disabled from the kit's json.</summary>
        static void StateColors(Ctx c, GameObject host, TMP_Text label, bool onPanel)
        {
            var sc = host.AddComponent<BevelsmithTextColors>();
            sc.label = label;
            if (onPanel)
            {
                sc.normal = sc.hover = sc.pressed = c.textLabel;
                sc.disabled = new Color(c.textLabel.r, c.textLabel.g, c.textLabel.b, 0.5f);
            }
            else
            {
                sc.normal = c.text;
                sc.hover = Hex(c.kit.colors.textHover);
                sc.pressed = Hex(c.kit.colors.textPressed);
                sc.disabled = Hex(c.kit.colors.textDisabled);
            }
            label.color = sc.normal;
        }

        /// <summary>Lays the root out around its label so longer words and translations fit: the root grows to the text plus the piece's slice margins plus 2 px.</summary>
        static void AutoSize(Ctx c, GameObject g, string piece, TextMeshProUGUI label, float minWidth, float minHeight, bool vertical)
        {
            Vector4 pad = Pad(c, piece);
            var lg = g.AddComponent<HorizontalLayoutGroup>();
            lg.padding = new RectOffset(Mathf.RoundToInt(pad.x), Mathf.RoundToInt(pad.z), vertical ? Mathf.RoundToInt(pad.y) : 0, vertical ? Mathf.RoundToInt(pad.w) : 0);
            lg.childAlignment = TextAnchor.MiddleCenter;
            lg.childControlWidth = true;
            lg.childControlHeight = vertical;
            lg.childForceExpandWidth = false;
            lg.childForceExpandHeight = false;
            var le = g.AddComponent<LayoutElement>();
            le.minWidth = minWidth;
            le.minHeight = minHeight;
            var fit = g.AddComponent<ContentSizeFitter>();
            fit.horizontalFit = ContentSizeFitter.FitMode.PreferredSize;
            fit.verticalFit = vertical ? ContentSizeFitter.FitMode.PreferredSize : ContentSizeFitter.FitMode.Unconstrained;
            RectTransform lr = label.rectTransform;
            lr.anchorMin = lr.anchorMax = lr.pivot = new Vector2(0.5f, 0.5f);
            lr.sizeDelta = new Vector2(TextWidth(c, label.text), c.kit.font.lineHeight);
            var rt = (RectTransform)g.transform;
            float w = Mathf.Max(minWidth, TextWidth(c, label.text) + pad.x + pad.z);
            float h = vertical ? Mathf.Max(minHeight, c.kit.font.lineHeight + pad.y + pad.w) : minHeight;
            rt.sizeDelta = new Vector2(w, h);
        }

        static void MakeButton(Ctx c, int u)
        {
            GameObject g = NewRoot("Button", 64 * u, Size(c, "button_normal").y);
            Image img = Img(c, g, "button_normal");
            var b = g.AddComponent<Button>();
            SpriteSwap(c, b, img, "button_hover", "button_pressed", "button_hover", "button_disabled");
            TextMeshProUGUI label = Txt(c, g.transform, "Label", "Button", c.text, TextAlignmentOptions.Center);
            // Allow vertical growth too so large custom fonts do not spill past the button borders.
            AutoSize(c, g, "button_normal", label, 48 * u, Size(c, "button_normal").y + BigFontExtra(c, u), false);
            StateColors(c, g, label, false);
            Prefab(c, g, "Button");
        }

        static void MakeCheckbox(Ctx c, int u)
        {
            Vector2 sz = Size(c, "checkbox_off");
            float rowH = Mathf.Max(sz.y, c.kit.font.lineHeight);
            GameObject g = NewRoot("Checkbox", sz.x + 4 * u + TextWidth(c, "Checkbox") + u, rowH);
            ToggleParts(c, g, "checkbox_off", "checkbox_on", null, sz, rowH);
            TextMeshProUGUI l = Txt(c, g.transform, "Label", "Checkbox", c.textLabel, TextAlignmentOptions.MidlineLeft);
            Stretch(l.rectTransform, sz.x + 4 * u, 0, 0, 0);
            StateColors(c, g, l, true);
            Prefab(c, g, "Checkbox");
        }

        static void MakeRadioGroup(Ctx c, int u)
        {
            Vector2 sz = Size(c, "radio_off");
            float rowH = Mathf.Max(sz.y, c.kit.font.lineHeight);
            float row = rowH + 3 * u;
            GameObject g = NewRoot("Radio Group", sz.x + 4 * u + Mathf.Max(TextWidth(c, "Option 1"), Mathf.Max(TextWidth(c, "Option 2"), TextWidth(c, "Option 3"))) + u, row * 3 - 3 * u);
            var group = g.AddComponent<ToggleGroup>();
            for (int i = 0; i < 3; i++)
            {
                RectTransform r = NewRect("Radio " + (i + 1), g.transform);
                Place(r, 0, i * row, g.GetComponent<RectTransform>().sizeDelta.x, rowH);
                Toggle t = ToggleParts(c, r.gameObject, "radio_off", "radio_on", null, sz, rowH);
                t.group = group;
                t.isOn = i == 0;
                TextMeshProUGUI l = Txt(c, r, "Label", "Option " + (i + 1), c.textLabel, TextAlignmentOptions.MidlineLeft);
                Stretch(l.rectTransform, sz.x + 4 * u, 0, 0, 0);
                StateColors(c, r.gameObject, l, true);
            }
            Prefab(c, g, "Radio Group");
        }

        /// <summary>How much taller than the built-in font (line height 12 kit px) the kit's font is, in canvas pixels; 0 for the
        /// built-in fonts. Fixed-height pieces grow by this so a big imported font fits, while the approved sizes for the
        /// built-in fonts stay exactly as they are.</summary>
        static float BigFontExtra(Ctx c, int u) { return Mathf.Max(0, c.kit.font.lineHeight - 12 * u); }

        static void MakeTabs(Ctx c, int u)
        {
            Vector2 sz = Size(c, "tab_unselected");
            Vector4 pad = Pad(c, "tab_unselected");
            // As tall as the editor's Options preview draws a tab (a text line under the top slice, plus 2 px), not just the
            // piece: on the piece alone a non-selected tab had no room under its capitals for a descender or a cedilla
            // (Gameplay, OYNANIŞ), which then hung below the tab.
            float h = Mathf.Max(sz.y + BigFontExtra(c, u), Mathf.Round(c.kit.font.lineHeight + pad.y));
            GameObject g = NewRoot("Tabs", 120 * u, h);
            var row = g.AddComponent<HorizontalLayoutGroup>();
            row.spacing = 2 * u;
            row.childAlignment = TextAnchor.LowerLeft;
            row.childControlWidth = true;
            row.childControlHeight = true;
            row.childForceExpandWidth = false;
            row.childForceExpandHeight = false;
            var fit = g.AddComponent<ContentSizeFitter>();
            fit.horizontalFit = ContentSizeFitter.FitMode.PreferredSize;
            fit.verticalFit = ContentSizeFitter.FitMode.PreferredSize;
            var group = g.AddComponent<ToggleGroup>();
            string[] names = { "Items", "Map", "Quests" };
            var tabRows = new List<HorizontalLayoutGroup>();
            RectTransform onTab = null;
            TextMeshProUGUI onLabel = null;
            float x = 0;
            for (int i = 0; i < 3; i++)
            {
                RectTransform r = NewRect("Tab " + names[i], g.transform);
                float w = Mathf.Max(sz.x, TextWidth(c, names[i]) + pad.x + pad.z);
                Place(r, x, 0, w, h);
                x += w + 2 * u;
                Image bg = Img(c, r.gameObject, "tab_unselected");
                var t = r.gameObject.AddComponent<Toggle>();
                Image sel = ImgChild(c, r, "Selected", "tab_selected", false);
                Stretch(sel.rectTransform);
                sel.gameObject.AddComponent<LayoutElement>().ignoreLayout = true;
                t.targetGraphic = bg;
                t.graphic = sel;
                t.group = group;
                t.isOn = i == 0;
                SpriteSwap(c, t, bg, "tab_hover", "tab_selected", "tab_unselected", "tab_disabled");
                // Tabs are light surfaces in most styles: label colour (as in the Godot theme), not the button text colour.
                TextMeshProUGUI label = Txt(c, r, "Label", names[i], c.textLabel, TextAlignmentOptions.Center);
                // The tab sizes itself to its text: slice margins + 2 px each side.
                var lg = r.gameObject.AddComponent<HorizontalLayoutGroup>();
                lg.padding = new RectOffset(Mathf.RoundToInt(pad.x), Mathf.RoundToInt(pad.z), 0, 0);
                lg.childAlignment = TextAnchor.MiddleCenter;
                lg.childControlWidth = true;
                lg.childControlHeight = false;
                lg.childForceExpandWidth = false;
                lg.childForceExpandHeight = false;
                var le = r.gameObject.AddComponent<LayoutElement>();
                le.minWidth = sz.x;
                le.minHeight = h;
                // Fixed height: the top padding of a non-selected tab (below) moves its label, it must not make that tab taller
                // than the others (with a tall font the row grew and the labels ended up level again).
                le.preferredHeight = h;
                RectTransform lr = label.rectTransform;
                lr.anchorMin = lr.anchorMax = lr.pivot = new Vector2(0.5f, 0.5f);
                lr.sizeDelta = new Vector2(TextWidth(c, names[i]), c.kit.font.lineHeight);
                StateColors(c, r.gameObject, label, true);
                // A non-selected tab is drawn lower (its art starts tabDrop units down): its label is centred in the part below that
                // (half the drop lower) instead of touching the tab's top edge, as the editor preview places it.
                var shift = r.gameObject.GetComponent<BevelsmithTextColors>();
                if (shift != null && c.kit.tabDrop > 0f)
                {
                    shift.label = label;
                    shift.moveLabelWhenOff = true;
                    shift.offDrop = Mathf.RoundToInt(c.kit.tabDrop);
                    if (!t.isOn) lg.padding = new RectOffset(lg.padding.left, lg.padding.right, shift.offDrop, 0);
                }
                tabRows.Add(lg);
                if (t.isOn) { onTab = r; onLabel = label; }
                if (c.hasTabColors)
                {
                    // Each tab state has its own art, so each has its own colour (selected stays while the tab is on).
                    var tc = r.gameObject.GetComponent<BevelsmithTextColors>();
                    tc.normal = c.textTabUnselected;
                    tc.hover = c.textTabHover;
                    tc.pressed = c.textTabSelected;
                    tc.disabled = c.textTabDisabled;
                    tc.hasOn = true;
                    tc.on = c.textTabSelected;
                    label.color = t.isOn ? tc.on : tc.normal;
                }
            }
            ((RectTransform)g.transform).sizeDelta = new Vector2(x - 2 * u, h);
            PlaceTabLabels(c, (h - sz.y) / 2f, g, onTab, onLabel, tabRows);
            Prefab(c, g, "Tabs");
        }

        /// <summary>The top of a label's capital letters A to Z (local to the label): what the editor centres. textBounds is the
        /// line box, which starts above the capitals by the font's own room for accents.</summary>
        public static float CapTop(TMP_Text t)
        {
            TMP_TextInfo ti = t.textInfo;
            float top = float.NegativeInfinity;
            for (int i = 0; ti != null && i < ti.characterCount; i++)
            {
                TMP_CharacterInfo ci = ti.characterInfo[i];
                if (!ci.isVisible || ci.character < 'A' || ci.character > 'Z') continue;
                top = Mathf.Max(top, ci.topLeft.y);
            }
            return float.IsNegativeInfinity(top) ? t.textBounds.max.y : top;
        }

        /// <summary>Moves the tab labels to where the editor draws them: the line box centred in the tab put the capitals at the
        /// tab's top edge (on Iron Forge's highlight). The kit says where the capitals of the selected tab belong; the label is
        /// measured as laid out and every tab's bottom padding moves it there (the non-selected tabs keep their top padding, so
        /// they stay half the drop lower). Kits from before 1.3 have no target and keep the old place.</summary>
        static void PlaceTabLabels(Ctx c, float taller, GameObject bar, RectTransform onTab, TextMeshProUGUI onLabel, List<HorizontalLayoutGroup> rows)
        {
            if (c.kit.tabLabelTop == null || c.kit.tabLabelTop.Length < 1 || onTab == null || onLabel == null) return;
            // A tab taller than the piece centres its label that much lower (half the extra height).
            float want = c.kit.tabLabelTop[0] + taller;
            // TextMeshPro lays out its text only under a Canvas: measure there, then put the bar back.
            Transform parent = bar.transform.parent;
            var canvasGo = new GameObject("Bevelsmith Measure", typeof(RectTransform), typeof(Canvas));
            if (canvasGo.scene != bar.scene) SceneManager.MoveGameObjectToScene(canvasGo, bar.scene);
            try
            {
                bar.transform.SetParent(canvasGo.transform, false);
                LayoutRebuilder.ForceRebuildLayoutImmediate((RectTransform)bar.transform);
                onLabel.ForceMeshUpdate(true, true);
                if (onLabel.textInfo == null || onLabel.textInfo.characterCount == 0) return;
                float inkTop = onLabel.rectTransform.localPosition.y + CapTop(onLabel);
                float gap = onTab.rect.yMax - inkTop;
                int bottom = -Mathf.RoundToInt(2f * (want - gap));
                foreach (var lg in rows) lg.padding = new RectOffset(lg.padding.left, lg.padding.right, lg.padding.top, bottom);
                LayoutRebuilder.ForceRebuildLayoutImmediate((RectTransform)bar.transform);
            }
            finally
            {
                bar.transform.SetParent(parent, false);
                UnityEngine.Object.DestroyImmediate(canvasGo);
            }
        }

        static void MakeTooltip(Ctx c, int u)
        {
            Vector4 pad = Pad(c, "tooltip");
            GameObject g = NewRoot("Tooltip", 80 * u, 24 * u);
            Img(c, g, "tooltip", false);
            TextMeshProUGUI t = Txt(c, g.transform, "Text", "Helpful hint", c.textTooltip, TextAlignmentOptions.Center);
            var lg = g.AddComponent<HorizontalLayoutGroup>();
            lg.padding = new RectOffset(Mathf.RoundToInt(pad.x), Mathf.RoundToInt(pad.z), Mathf.RoundToInt(pad.y), Mathf.RoundToInt(pad.w));
            lg.childAlignment = TextAnchor.MiddleCenter;
            lg.childControlWidth = true;
            lg.childControlHeight = true;
            lg.childForceExpandWidth = false;
            lg.childForceExpandHeight = false;
            var fit = g.AddComponent<ContentSizeFitter>();
            fit.horizontalFit = ContentSizeFitter.FitMode.PreferredSize;
            fit.verticalFit = ContentSizeFitter.FitMode.PreferredSize;
            ((RectTransform)g.transform).sizeDelta = new Vector2(TextWidth(c, t.text) + pad.x + pad.z, c.kit.font.lineHeight + pad.y + pad.w);
            Prefab(c, g, "Tooltip");
        }

        // ---- layout helpers (round 3): containers are laid out by layout groups, never by hand-placed numbers.

        static RectOffset Off(Vector4 p) { return new RectOffset(Mathf.RoundToInt(p.x), Mathf.RoundToInt(p.z), Mathf.RoundToInt(p.y), Mathf.RoundToInt(p.w)); }

        /// <summary>A vertical stack. control = the group sets its children's sizes (text rows); otherwise children keep their own size.</summary>
        static VerticalLayoutGroup VGroup(GameObject g, Vector4 pad, float spacing, bool control)
        {
            var v = g.AddComponent<VerticalLayoutGroup>();
            v.padding = Off(pad);
            v.spacing = spacing;
            v.childAlignment = TextAnchor.UpperLeft;
            v.childControlWidth = control;
            v.childControlHeight = control;
            v.childForceExpandWidth = control;
            v.childForceExpandHeight = false;
            return v;
        }

        static HorizontalLayoutGroup HGroup(GameObject g, Vector4 pad, float spacing, bool control)
        {
            var h = g.AddComponent<HorizontalLayoutGroup>();
            h.padding = Off(pad);
            h.spacing = spacing;
            h.childAlignment = TextAnchor.UpperLeft;
            h.childControlWidth = control;
            h.childControlHeight = control;
            h.childForceExpandWidth = false;
            h.childForceExpandHeight = false;
            return h;
        }

        static void Fit(GameObject g, bool horizontal, bool vertical)
        {
            var f = g.AddComponent<ContentSizeFitter>();
            f.horizontalFit = horizontal ? ContentSizeFitter.FitMode.PreferredSize : ContentSizeFitter.FitMode.Unconstrained;
            f.verticalFit = vertical ? ContentSizeFitter.FitMode.PreferredSize : ContentSizeFitter.FitMode.Unconstrained;
        }

        static void MakePanel(Ctx c, int u)
        {
            // A panel holds its content with the piece's margins + 2 px as padding and grows downwards to fit it.
            GameObject g = NewRoot("Panel", 100 * u, 70 * u);
            Img(c, g, "panel");
            VGroup(g, Pad(c, "panel"), 3 * u, false);
            Fit(g, true, true);
            var ple = g.AddComponent<LayoutElement>();
            ple.minWidth = 100 * u;
            ple.minHeight = 70 * u;
            Prefab(c, g, "Panel");
        }

        static Button CloseButton(Ctx c, Transform parent)
        {
            RectTransform rt = NewRect("Close Button", parent);
            Vector2 sz = Size(c, "close_normal");
            Place(rt, 0, 0, sz.x, sz.y);
            var le = rt.gameObject.AddComponent<LayoutElement>();
            le.preferredWidth = sz.x;
            le.preferredHeight = sz.y;
            Image img = Img(c, rt.gameObject, "close_normal");
            var b = rt.gameObject.AddComponent<Button>();
            SpriteSwap(c, b, img, "close_hover", "close_pressed", "close_hover", "close_normal");
            return b;
        }

        static void MakeWindow(Ctx c, int u)
        {
            // Window = padded column: a title row (title text + close button, as tall as the taller one), then Content.
            GameObject g = NewRoot("Window", 124 * u, 60 * u);
            Img(c, g, "panel");
            VGroup(g, Pad(c, "panel"), 2 * u, true);
            Fit(g, true, true);
            var wle = g.AddComponent<LayoutElement>();
            wle.minWidth = 100 * u;
            wle.minHeight = 60 * u;
            RectTransform row = NewRect("Title Row", g.transform);
            HorizontalLayoutGroup rowGroup = HGroup(row.gameObject, Vector4.zero, 2 * u, true);
            rowGroup.childAlignment = TextAnchor.MiddleLeft;
            TextMeshProUGUI title = Txt(c, row, "Title", "Window", c.textLabel, TextAlignmentOptions.MidlineLeft);
            title.gameObject.AddComponent<LayoutElement>().flexibleWidth = 1;
            CloseButton(c, row);
            RectTransform body = NewRect("Content", g.transform);
            VGroup(body.gameObject, Vector4.zero, 3 * u, false);
            Fit(body.gameObject, false, true);
            Prefab(c, g, "Window");
        }

        static void MakeDialogue(Ctx c, int u)
        {
            // Name line, then the wrapped text; the box grows with the text's preferred height.
            GameObject g = NewRoot("Dialogue Box", 124 * u, 60 * u);
            Img(c, g, "panel");
            VGroup(g, Pad(c, "panel"), 2 * u, true);
            Fit(g, false, true);
            Txt(c, g.transform, "Name", "Innkeeper", c.textLabel, TextAlignmentOptions.TopLeft);
            TextMeshProUGUI body = Txt(c, g.transform, "Text", "Welcome, traveller. Can I get you a drink?", c.textLabel, TextAlignmentOptions.TopLeft);
            WrapText(body, true);
            Prefab(c, g, "Dialogue Box");
        }

        static void MakeSlider(Ctx c, int u)
        {
            Vector2 grab = Size(c, "slider_grabber_normal");
            float h = grab.y;
            GameObject g = NewRoot("Slider", 72 * u, h);
            var slider = g.AddComponent<Slider>();
            RectTransform bg = NewRect("Background", g.transform);
            Img(c, bg.gameObject, "inset");
            bg.anchorMin = new Vector2(0, 0.5f); bg.anchorMax = new Vector2(1, 0.5f);
            bg.sizeDelta = new Vector2(0, 6 * u);
            RectTransform fillArea = NewRect("Fill Area", g.transform);
            fillArea.anchorMin = new Vector2(0, 0.5f); fillArea.anchorMax = new Vector2(1, 0.5f);
            fillArea.offsetMin = new Vector2(2 * u, -2 * u); fillArea.offsetMax = new Vector2(-2 * u, 2 * u);
            Image fill = ImgChild(c, fillArea, "Fill", "bar_fill", false);
            fill.rectTransform.anchorMin = Vector2.zero; fill.rectTransform.anchorMax = new Vector2(0, 1);
            fill.rectTransform.sizeDelta = Vector2.zero; // the Slider moves only the anchors: any width here would stick out past the track
            RectTransform area = NewRect("Handle Slide Area", g.transform);
            Stretch(area, grab.x / 2, 0, grab.x / 2, 0);
            Image handle = ImgChild(c, area, "Handle", "slider_grabber_normal");
            handle.rectTransform.anchorMin = new Vector2(0, 0); handle.rectTransform.anchorMax = new Vector2(0, 1);
            handle.rectTransform.sizeDelta = new Vector2(grab.x, 0);
            slider.fillRect = fill.rectTransform;
            slider.handleRect = handle.rectTransform;
            slider.direction = Slider.Direction.LeftToRight;
            slider.value = 0.5f;
            SpriteSwap(c, slider, handle, "slider_grabber_hover", "slider_grabber_hover", "slider_grabber_hover", "slider_grabber_normal");
            Prefab(c, g, "Slider");
        }

        static Toggle ToggleParts(Ctx c, GameObject g, string off, string on, string offDisabled, Vector2 size, float rowH = 0)
        {
            var t = g.AddComponent<Toggle>();
            RectTransform bg = NewRect("Background", g.transform);
            Place(bg, 0, rowH > size.y ? (rowH - size.y) / 2 : 0, size.x, size.y);
            Image bgImg = Img(c, bg.gameObject, off);
            Image check = ImgChild(c, bg, "Checkmark", on, false);
            Stretch(check.rectTransform);
            t.targetGraphic = bgImg;
            t.graphic = check;
            t.isOn = true;
            if (offDisabled != null) SpriteSwap(c, t, bgImg, null, null, null, offDisabled);
            else t.transition = Selectable.Transition.None;
            return t;
        }

        static void MakeToggle(Ctx c, int u)
        {
            Vector2 sz = Size(c, "toggle_off");
            GameObject g = NewRoot("Toggle", sz.x, sz.y);
            ToggleParts(c, g, "toggle_off", "toggle_on", "toggle_off_disabled", sz);
            Prefab(c, g, "Toggle");
        }

        static void MakeProgress(Ctx c, int u)
        {
            GameObject g = NewRoot("Progress Bar", 72 * u, 10 * u);
            Img(c, g, "inset", false);
            Image fill = ImgChild(c, g.transform, "Fill", "bar_fill", false);
            Stretch(fill.rectTransform, 2 * u, 2 * u, 2 * u, 2 * u);
            // The fill is a child you resize: set its right anchor (0..1) to show a percentage.
            fill.rectTransform.anchorMax = new Vector2(0.6f, 1);
            fill.rectTransform.offsetMax = new Vector2(0, -2 * u);
            Prefab(c, g, "Progress Bar");
        }

        static void FillScrollbar(Ctx c, Scrollbar sb, int u)
        {
            RectTransform area = NewRect("Sliding Area", sb.transform);
            Stretch(area, 2 * u, 2 * u, 2 * u, 2 * u);
            Image handle = ImgChild(c, area, "Handle", "scroll_thumb_normal");
            handle.rectTransform.sizeDelta = Vector2.zero;
            sb.handleRect = handle.rectTransform;
            sb.direction = Scrollbar.Direction.BottomToTop;
            sb.size = 0.4f;
            SpriteSwap(c, sb, handle, "scroll_thumb_hover", "scroll_thumb_pressed", "scroll_thumb_hover", "scroll_thumb_normal");
        }

        static Scrollbar ScrollbarParts(Ctx c, Transform parent, string name, int u)
        {
            RectTransform rt = NewRect(name, parent);
            Img(c, rt.gameObject, "inset");
            var sb = rt.gameObject.AddComponent<Scrollbar>();
            FillScrollbar(c, sb, u);
            return sb;
        }

        static void MakeScrollbar(Ctx c, int u)
        {
            GameObject g = NewRoot("Scrollbar", 12 * u, 70 * u);
            Img(c, g, "inset");
            var sb = g.AddComponent<Scrollbar>();
            FillScrollbar(c, sb, u);
            Prefab(c, g, "Scrollbar");
        }

        static void MakeScrollView(Ctx c, int u)
        {
            GameObject g = NewRoot("Scroll View", 100 * u, 70 * u);
            Img(c, g, "inset", true);
            var sr = g.AddComponent<ScrollRect>();
            sr.horizontal = false;
            sr.vertical = true;
            sr.movementType = ScrollRect.MovementType.Clamped;
            RectTransform vp = NewRect("Viewport", g.transform);
            Stretch(vp, 2 * u, 2 * u, 14 * u, 2 * u);
            vp.gameObject.AddComponent<RectMask2D>();
            RectTransform content = NewRect("Content", vp);
            content.anchorMin = new Vector2(0, 1); content.anchorMax = new Vector2(1, 1); content.pivot = new Vector2(0.5f, 1);
            // 12 lines at the kit's scaled lineHeight plus the text rect's 2u top and 2u bottom margins.
            content.sizeDelta = new Vector2(0, 12 * c.kit.font.lineHeight + 4 * u);
            string body = "";
            for (int i = 1; i <= 12; i++) body += "Line " + i + (i < 12 ? "\n" : "");
            TextMeshProUGUI t = Txt(c, content, "Text", body, c.textInset, TextAlignmentOptions.TopLeft);
            Stretch(t.rectTransform, 2 * u, 2 * u, 2 * u, 2 * u);
#if UNITY_2023_2_OR_NEWER
            t.textWrappingMode = TextWrappingModes.NoWrap;
#endif
            // Vertical scrollbar on the right.
            Scrollbar sb = ScrollbarParts(c, g.transform, "Scrollbar Vertical", u);
            var srt = (RectTransform)sb.transform;
            srt.anchorMin = new Vector2(1, 0); srt.anchorMax = new Vector2(1, 1); srt.pivot = new Vector2(1, 0.5f);
            srt.offsetMin = new Vector2(-12 * u, 2 * u); srt.offsetMax = new Vector2(-2 * u, -2 * u);
            sr.viewport = vp;
            sr.content = content;
            sr.verticalScrollbar = sb;
            sr.verticalScrollbarVisibility = ScrollRect.ScrollbarVisibility.Permanent;
            sr.verticalScrollbarSpacing = 0;
            Prefab(c, g, "Scroll View");
        }

        static void MakeInput(Ctx c, int u)
        {
            Vector4 ipad = Pad(c, "inset");
            float w = Mathf.Max(72 * u, TextWidth(c, "Type here...") + ipad.x + ipad.z);
            GameObject g = NewRoot("Input Field", w, Mathf.Max(18 * u, c.kit.font.lineHeight + ipad.y + ipad.w));
            Image bg = Img(c, g, "inset");
            var input = g.AddComponent<TMP_InputField>();
            RectTransform area = NewRect("Text Area", g.transform);
            Stretch(area, ipad.x, ipad.y, ipad.z, ipad.w);
            area.gameObject.AddComponent<RectMask2D>();
            TextMeshProUGUI ph = Txt(c, area, "Placeholder", "Type here...", c.textInsetPlaceholder, TextAlignmentOptions.MidlineLeft);
            TextMeshProUGUI tx = Txt(c, area, "Text", "", c.textInset, TextAlignmentOptions.MidlineLeft);
            tx.raycastTarget = true;
            input.targetGraphic = bg;
            input.textViewport = area;
            input.textComponent = tx;
            input.placeholder = ph;
            input.fontAsset = tx.font;
            input.pointSize = c.kit.font.size;
            Prefab(c, g, "Input Field");
        }

        static void MakeDropdown(Ctx c, int u)
        {
            Vector2 arrow = Size(c, "arrow_down");
            Vector4 bpad = Pad(c, "button_normal");
            float optW = Mathf.Max(TextWidth(c, "Option A"), Mathf.Max(TextWidth(c, "Option B"), TextWidth(c, "Option C")));
            float w = Mathf.Max(72 * u, optW + Mathf.Max(24 * u, bpad.x + bpad.z));
            float h = 18 * u + BigFontExtra(c, u);
            GameObject g = NewRoot("Dropdown", w, h);
            Image bg = Img(c, g, "button_normal");
            var dd = g.AddComponent<TMP_Dropdown>();
            SpriteSwap(c, dd, bg, "button_hover", "button_pressed", "button_hover", "button_disabled");
            TextMeshProUGUI label = Txt(c, g.transform, "Label", "Option A", c.text, TextAlignmentOptions.MidlineLeft);
            Stretch(label.rectTransform, 6 * u, 0, 18 * u, 0);
            label.overflowMode = TextOverflowModes.Ellipsis;
            StateColors(c, g, label, false);
            Image arr = ImgChild(c, g.transform, "Arrow", "arrow_down", false);
            arr.rectTransform.anchorMin = arr.rectTransform.anchorMax = new Vector2(1, 0.5f);
            arr.rectTransform.pivot = new Vector2(1, 0.5f);
            arr.rectTransform.sizeDelta = arrow;
            arr.rectTransform.anchoredPosition = new Vector2(-6 * u, 0);

            // Template list (hidden): Template > Viewport > Content > Item (Toggle) ; Template > Scrollbar.
            float itemH = 16 * u + BigFontExtra(c, u);
            RectTransform tpl = NewRect("Template", g.transform);
            Img(c, tpl.gameObject, "inset");
            tpl.anchorMin = new Vector2(0, 0); tpl.anchorMax = new Vector2(1, 0); tpl.pivot = new Vector2(0.5f, 1);
            tpl.anchoredPosition = Vector2.zero;
            tpl.sizeDelta = new Vector2(0, Mathf.Max(58 * u, itemH * 3 + 10 * u));
            var sr = tpl.gameObject.AddComponent<ScrollRect>();
            sr.horizontal = false;
            sr.movementType = ScrollRect.MovementType.Clamped;
            RectTransform vp = NewRect("Viewport", tpl);
            Stretch(vp, 2 * u, 2 * u, 14 * u, 2 * u);
            vp.gameObject.AddComponent<RectMask2D>();
            RectTransform content = NewRect("Content", vp);
            content.anchorMin = new Vector2(0, 1); content.anchorMax = new Vector2(1, 1); content.pivot = new Vector2(0.5f, 1);
            content.sizeDelta = new Vector2(0, itemH + 2 * u);
            RectTransform item = NewRect("Item", content);
            item.anchorMin = new Vector2(0, 0.5f); item.anchorMax = new Vector2(1, 0.5f);
            item.sizeDelta = new Vector2(0, itemH);
            var itemToggle = item.gameObject.AddComponent<Toggle>();
            Image itemBg = ImgChild(c, item, "Item Background", "slot_hover", true);
            Stretch(itemBg.rectTransform);
            itemBg.type = Image.Type.Simple;
            itemBg.enabled = false;
            Image check = ImgChild(c, item, "Item Checkmark", "radio_on", false);
            check.rectTransform.anchorMin = check.rectTransform.anchorMax = new Vector2(0, 0.5f);
            check.rectTransform.pivot = new Vector2(0, 0.5f);
            check.rectTransform.sizeDelta = Size(c, "radio_on");
            check.rectTransform.anchoredPosition = new Vector2(3 * u, 0);
            TextMeshProUGUI itemLabel = Txt(c, item, "Item Label", "Option A", c.textInset, TextAlignmentOptions.MidlineLeft);
            Stretch(itemLabel.rectTransform, 18 * u, 0, 4 * u, 0);
            itemLabel.overflowMode = TextOverflowModes.Ellipsis;
            itemToggle.targetGraphic = itemBg;
            itemToggle.graphic = check;
            itemToggle.isOn = true;
            itemToggle.transition = Selectable.Transition.None;
            // The hover highlight: the background image shows while the pointer is over the item.
            itemToggle.transition = Selectable.Transition.ColorTint;
            ColorBlock cb = itemToggle.colors;
            cb.normalColor = new Color(1, 1, 1, 0);
            cb.highlightedColor = Color.white;
            cb.selectedColor = Color.white;
            cb.pressedColor = Color.white;
            itemToggle.colors = cb;
            itemBg.enabled = true;
            Scrollbar sb = ScrollbarParts(c, tpl, "Scrollbar", u);
            var srt = (RectTransform)sb.transform;
            srt.anchorMin = new Vector2(1, 0); srt.anchorMax = new Vector2(1, 1); srt.pivot = new Vector2(1, 0.5f);
            srt.offsetMin = new Vector2(-12 * u, 2 * u); srt.offsetMax = new Vector2(-2 * u, -2 * u);
            sr.viewport = vp;
            sr.content = content;
            sr.verticalScrollbar = sb;
            sr.verticalScrollbarVisibility = ScrollRect.ScrollbarVisibility.AutoHideAndExpandViewport;
            tpl.gameObject.SetActive(false);

            dd.template = tpl;
            dd.captionText = label;
            dd.itemText = itemLabel;
            dd.options = new List<TMP_Dropdown.OptionData>
            {
                new TMP_Dropdown.OptionData("Option A"), new TMP_Dropdown.OptionData("Option B"), new TMP_Dropdown.OptionData("Option C"),
            };
            dd.value = 0;
            Prefab(c, g, "Dropdown");
        }

        static void MakeSlot(Ctx c, int u)
        {
            Vector2 sz = Size(c, "slot");
            GameObject g = NewRoot("Inventory Slot", sz.x, sz.y);
            Image img = Img(c, g, "slot");
            var b = g.AddComponent<Button>();
            SpriteSwap(c, b, img, "slot_hover", "slot_selected", "slot_selected", "slot");
            Prefab(c, g, "Inventory Slot");
        }

        // ------------------------------------------------------------------ the sample scene

        static void AddInputModule(GameObject es)
        {
            // Pick the module for the project's Active Input Handling: ENABLE_INPUT_SYSTEM is only defined when the
            // new Input System is on, and the old StandaloneInputModule throws every frame when it is not.
#if BEVELSMITH_INPUTSYSTEM && ENABLE_INPUT_SYSTEM
            var m = es.AddComponent<InputSystemUIInputModule>();
            m.AssignDefaultActions();
#else
            es.AddComponent<StandaloneInputModule>();
#endif
        }

        static GameObject PutIn(Ctx c, Transform parent, string prefab, float w, float h)
        {
            var asset = AssetDatabase.LoadAssetAtPath<GameObject>(c.dir + "/Prefabs/" + prefab + ".prefab");
            if (asset == null) throw new InvalidOperationException("missing prefab " + prefab);
            var inst = (GameObject)PrefabUtility.InstantiatePrefab(asset, parent);
            var rt = (RectTransform)inst.transform;
            Vector2 size = rt.sizeDelta;
            rt.sizeDelta = new Vector2(w > 0 ? w * c.u : size.x, h > 0 ? h * c.u : size.y);
            return inst;
        }

        /// <summary>A top-level column: children stacked downwards, sized to them, placed at (x, y) in 1x pixels.</summary>
        static GameObject Group(Transform parent, string name, float x, float y, int u)
        {
            RectTransform rt = NewRect(name, parent);
            VGroup(rt.gameObject, Vector4.zero, 6 * u, false);
            Fit(rt.gameObject, true, true);
            Place(rt, x * u, y * u, 0, 0);
            return rt.gameObject;
        }

        /// <summary>Sample-scene panels and windows take the size of their content (the prefab's minimum size is for a lone prefab).</summary>
        static void Natural(GameObject g)
        {
            var le = g.GetComponent<LayoutElement>();
            if (le != null) { le.minWidth = 0; le.minHeight = 0; }
        }

        static void Settle(GameObject[] columns)
        {
            for (int pass = 0; pass < 3; pass++)
            {
                foreach (GameObject col in columns) LayoutRebuilder.ForceRebuildLayoutImmediate((RectTransform)col.transform);
                Canvas.ForceUpdateCanvases();
            }
        }

        static GameObject Row(Transform parent, string name, float spacing)
        {
            RectTransform rt = NewRect(name, parent);
            HGroup(rt.gameObject, Vector4.zero, spacing, false);
            Fit(rt.gameObject, true, true);
            return rt.gameObject;
        }

        static void BuildScene(Ctx c)
        {
            // Build into a temporary additive scene so the user's open scenes and unsaved edits are never touched.
            // Unity refuses to add a scene next to an untitled unsaved one (a fresh project starts with one): then the
            // untitled scene is replaced as before, after Unity's own "save changes?" question if it holds edits.
            string scenePath = c.dir + "/" + c.kitName + " Sample.unity";
            // The old sample scene itself may be open: e.g. the kit folder was deleted and imported again while it was
            // open. Unity keeps the deleted scene loaded, its prefab links now point at prefabs that no longer exist, and a
            // Ctrl+S would write that broken copy over the fresh one. So the fresh scene takes its place and stays open.
            Scene stale = default(Scene);
            for (int i = 0; i < SceneManager.sceneCount; i++)
            {
                Scene open = SceneManager.GetSceneAt(i);
                if (string.Equals(open.path, scenePath, StringComparison.OrdinalIgnoreCase)) stale = open;
            }
            bool replacing = stale.IsValid();
            bool staleWasActive = replacing && stale == SceneManager.GetActiveScene();
            bool untitledOpen = false;
            for (int i = 0; i < SceneManager.sceneCount; i++)
                if (string.IsNullOrEmpty(SceneManager.GetSceneAt(i).path)) untitledOpen = true;
            bool single = untitledOpen || (replacing && SceneManager.sceneCount == 1);
            // B41: a Single-mode NewScene closes every open scene, so ask first when one of them (other than the stale
            // sample, which is replaced on purpose) holds unsaved edits. An additive build never touches the open scenes.
            bool dirtyOther = false;
            for (int i = 0; i < SceneManager.sceneCount; i++)
            {
                Scene open = SceneManager.GetSceneAt(i);
                if (open.isDirty && open != stale) dirtyOther = true;
            }
            if (single && dirtyOther && !EditorSceneManager.SaveCurrentModifiedScenesIfUserWantsTo())
            {
                Debug.Log("Bevelsmith: the sample scene for " + c.kitName + " was not built because an open scene has unsaved changes. Save it, then use Tools > Bevelsmith > Build prefabs and sample scene.");
                return;
            }
            if (replacing && SceneManager.sceneCount > 1) EditorSceneManager.CloseScene(stale, true);
            Scene prevActive = SceneManager.GetActiveScene();
            Scene scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, single ? NewSceneMode.Single : NewSceneMode.Additive);
            try
            {
                SceneManager.SetActiveScene(scene);
                var camGo = new GameObject("Main Camera", typeof(Camera), typeof(AudioListener));
                camGo.tag = "MainCamera";
                var cam = camGo.GetComponent<Camera>();
                cam.clearFlags = CameraClearFlags.SolidColor;
                cam.backgroundColor = new Color(0.16f, 0.17f, 0.2f);
                camGo.transform.position = new Vector3(0, 0, -10);

                var canvasGo = new GameObject("Canvas", typeof(Canvas), typeof(CanvasScaler), typeof(GraphicRaycaster));
                var canvas = canvasGo.GetComponent<Canvas>();
                canvas.renderMode = RenderMode.ScreenSpaceOverlay;
                canvas.pixelPerfect = true;
                var scaler = canvasGo.AddComponent<BevelsmithPixelScaler>();
                scaler.referenceWidth = c.kit.screen.width;
                scaler.referenceHeight = c.kit.screen.height;

                var es = new GameObject("EventSystem", typeof(EventSystem));
                AddInputModule(es);

                // A small game screen built from layout groups: three columns, every control inside a window or panel (label
                // colours are made for panels, never for the bare camera background). Windows and panels are as wide as
                // their content needs, heights come from the content; paddings and spacings are kit pixels times the kit scale.
                // The Canvas' reference size is the kit's screen, or the content's size when a big frame needs more room.
                Transform t = canvasGo.transform;
                int u = c.u;
                GameObject left = Group(t, "Left Column", 6, 6, u);
                GameObject win = PutIn(c, left.transform, "Window", 0, 0);
                Natural(win);
                Transform winBody = win.transform.Find("Content");
                PutIn(c, winBody, "Checkbox", 0, 0);
                PutIn(c, winBody, "Toggle", 0, 0);
                PutIn(c, winBody, "Radio Group", 0, 0);
                GameObject dialogue = PutIn(c, left.transform, "Dialogue Box", 0, 0);

                GameObject mid = Group(t, "Middle Column", 0, 6, u);
                GameObject pb = PutIn(c, mid.transform, "Panel", 0, 0);
                Natural(pb);
                PutIn(c, pb.transform, "Button", 0, 0);
                PutIn(c, pb.transform, "Slider", 0, 0);
                PutIn(c, pb.transform, "Progress Bar", 0, 0);
                PutIn(c, pb.transform, "Input Field", 0, 0);
                PutIn(c, pb.transform, "Dropdown", 0, 0);
                PutIn(c, mid.transform, "Tabs", 0, 0);
                GameObject pd = PutIn(c, mid.transform, "Panel", 0, 0);
                Natural(pd);
                GameObject slots = Row(pd.transform, "Slots", 4 * u);
                PutIn(c, slots.transform, "Inventory Slot", 0, 0);
                PutIn(c, slots.transform, "Inventory Slot", 0, 0);
                PutIn(c, slots.transform, "Inventory Slot", 0, 0);

                GameObject right = Group(t, "Right Column", 0, 6, u);
                GameObject pc = PutIn(c, right.transform, "Panel", 0, 0);
                Natural(pc);
                GameObject scrollRow = Row(pc.transform, "Scroll Row", 3 * u);
                PutIn(c, scrollRow.transform, "Scroll View", 56, 70);
                PutIn(c, scrollRow.transform, "Scrollbar", 0, 0);
                PutIn(c, pc.transform, "Tooltip", 0, 0);

                // Settle the layout, then line the columns up side by side and give the dialogue the window's width.
                GameObject[] columns = { left, mid, right };
                Settle(columns);
                var dr = (RectTransform)dialogue.transform;
                dr.sizeDelta = new Vector2(((RectTransform)win.transform).sizeDelta.x, dr.sizeDelta.y);
                Settle(columns);
                float x = 6 * u;
                float maxRight = 0, maxBottom = 0;
                foreach (GameObject col in columns)
                {
                    var crt = (RectTransform)col.transform;
                    crt.anchoredPosition = new Vector2(x, crt.anchoredPosition.y);
                    x += crt.sizeDelta.x + 6 * u;
                    maxRight = Mathf.Max(maxRight, x - 6 * u);
                    maxBottom = Mathf.Max(maxBottom, -crt.anchoredPosition.y + crt.sizeDelta.y);
                }
                // Reference size: the kit's screen, or bigger (whole kit pixels) when the frames need more room.
                scaler.referenceWidth = Mathf.Max(c.kit.screen.width, Mathf.CeilToInt((maxRight + 6 * u) / u) * u);
                scaler.referenceHeight = Mathf.Max(c.kit.screen.height, Mathf.CeilToInt((maxBottom + 6 * u) / u) * u);

                var cursor = canvasGo.AddComponent<BevelsmithCursor>();
                string cursorPath = c.dir + "/Sprites/cursor_normal.png";
                cursor.cursor = AssetDatabase.LoadAssetAtPath<Texture2D>(cursorPath);
                cursor.hover = AssetDatabase.LoadAssetAtPath<Texture2D>(c.dir + "/Sprites/cursor_hover.png");
                cursor.pressed = AssetDatabase.LoadAssetAtPath<Texture2D>(c.dir + "/Sprites/cursor_pressed.png");
                if (c.kit.cursors != null)
                    foreach (BCursor k in c.kit.cursors)
                    {
                        if (k.name == "cursor_normal") cursor.hotspot = new Vector2(k.x, k.y);
                        else if (k.name == "cursor_hover") cursor.hoverHotspot = new Vector2(k.x, k.y);
                        else if (k.name == "cursor_pressed") cursor.pressedHotspot = new Vector2(k.x, k.y);
                    }

                EditorSceneManager.SaveScene(scene, scenePath);
            }
            finally
            {
                if (replacing && scene.IsValid() && scene.isLoaded)
                {
                    // The user had the sample open: leave the fresh copy open where the old one was.
                    if (!staleWasActive && prevActive.IsValid() && prevActive.isLoaded) SceneManager.SetActiveScene(prevActive);
                }
                else
                {
                    if (prevActive.IsValid() && prevActive.isLoaded) SceneManager.SetActiveScene(prevActive);
                    if (scene.IsValid() && scene.isLoaded && SceneManager.sceneCount > 1) EditorSceneManager.CloseScene(scene, true);
                }
            }
        }
    }

    /// <summary>Builds a kit once, right after its slices file is imported, if it has no Prefabs folder yet.</summary>
    public class BevelsmithAutoBuild : AssetPostprocessor
    {
        static void OnPostprocessAllAssets(string[] imported, string[] deleted, string[] moved, string[] movedFrom)
        {
            foreach (string path in imported)
            {
                if (!path.EndsWith("/" + BevelsmithBuilder.SliceFile, StringComparison.Ordinal)) continue;
                string kitDir = Path.GetDirectoryName(Path.GetDirectoryName(path)).Replace('\\', '/');
                EditorApplication.delayCall += () => TryBuild(kitDir, 0);
            }
        }

        static void TryBuild(string kitDir, int attempt)
        {
            if (Directory.Exists(kitDir + "/Prefabs"))
            {
                // Already built: never overwrite the user's prefabs. The working screens are separate: built once if they are missing.
                BevelsmithBuilder.ScreensForExistingKit(kitDir);
                return;
            }
            if (!SpritesReady(kitDir))
            {
                if (attempt < 40) EditorApplication.delayCall += () => TryBuild(kitDir, attempt + 1);
                else Debug.Log("Bevelsmith: the sprites of " + kitDir + " are not ready; use Tools > Bevelsmith > Build prefabs and sample scene.");
                return;
            }
            BevelsmithBuilder.BuildKit(kitDir);
        }

        static bool SpritesReady(string kitDir) { return BevelsmithBuilder.AreSpritesReady(kitDir); }
    }
}
#else
using UnityEditor;
using UnityEngine;

namespace Bevelsmith
{
    /// <summary>uGUI or TextMeshPro is missing: the prefab builder is switched off (the sprite importer still works).</summary>
    [InitializeOnLoad]
    static class BevelsmithBuilderNotice
    {
        static BevelsmithBuilderNotice()
        {
            if (SessionState.GetBool("Bevelsmith.NoticeShown", false)) return;
            SessionState.SetBool("Bevelsmith.NoticeShown", true);
            Debug.Log("Bevelsmith: the prefab and sample scene builder needs the Unity UI (uGUI) and TextMeshPro packages. Add them in Window > Package Manager, then use Tools > Bevelsmith > Build prefabs and sample scene. The sprites still import normally.");
        }
    }
}
#endif
