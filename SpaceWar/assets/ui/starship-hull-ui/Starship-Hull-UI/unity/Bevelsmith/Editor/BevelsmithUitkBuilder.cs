// Bevelsmith UI Toolkit theme builder (Editor only). Keep it in an Editor folder.
//
// The kit's UI Toolkit files (Assets/Bevelsmith/<Kit>/UI Toolkit/) are plain text: a style sheet (.uss), a theme
// (.tss) and a sample (.uxml). This script adds the two things that cannot be shipped as text, once per kit, right
// after the kit is imported:
//   Font/<Kit> Pixel Font UITK.asset           the kit's bitmap font (font.fnt + font.png) as a UI Toolkit font asset
//   UI Toolkit/<Kit> Font.uss                    rewritten to use that font for the whole panel
//   UI Toolkit/<Kit> Panel Settings.asset        Panel Settings with the kit's theme at a whole-number pixel scale
// Files that already exist are left alone; Tools > Bevelsmith > Build UI Toolkit theme rebuilds them on purpose.
// Needs Unity 6.0 or newer (UI Toolkit text with font assets); on older Unity the style sheet still works with Unity's font.
#if UNITY_6000_0_OR_NEWER
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Reflection;
using UnityEditor;
using UnityEngine;
using UnityEngine.TextCore.LowLevel;
using UnityEngine.UIElements;
using FontAsset = UnityEngine.TextCore.Text.FontAsset;

namespace Bevelsmith
{
    public class BevelsmithUitkBuilder : AssetPostprocessor
    {
        public const string Folder = "UI Toolkit";
        const string Root = "Assets/Bevelsmith";

        static string ThemePath(string kitDir, string kit) { return kitDir + "/" + Folder + "/" + kit + " Theme.tss"; }
        static string FontUssPath(string kitDir, string kit) { return kitDir + "/" + Folder + "/" + kit + " Font.uss"; }
        static string PanelSettingsPath(string kitDir, string kit) { return kitDir + "/" + Folder + "/" + kit + " Panel Settings.asset"; }
        public static string FontAssetPath(string kitDir, string kit) { return kitDir + "/Font/" + kit + " Pixel Font UITK.asset"; }

        static void OnPostprocessAllAssets(string[] imported, string[] deleted, string[] moved, string[] movedFrom)
        {
            foreach (string path in imported)
            {
                if (!path.StartsWith(Root + "/", StringComparison.Ordinal) || !path.EndsWith(" Theme.tss", StringComparison.Ordinal)) continue;
                string folder = Path.GetDirectoryName(path).Replace('\\', '/');
                if (Path.GetFileName(folder) != Folder) continue;
                string kitDir = Path.GetDirectoryName(folder).Replace('\\', '/');
                EditorApplication.delayCall += () => TryBuild(kitDir, false, 0);
            }
        }

        [MenuItem("Tools/Bevelsmith/Build UI Toolkit theme")]
        static void RebuildAllFromMenu()
        {
            int n = 0;
            if (Directory.Exists(Root))
                foreach (string d in Directory.GetDirectories(Root))
                {
                    string kitDir = d.Replace('\\', '/');
                    if (File.Exists(ThemePath(kitDir, Path.GetFileName(kitDir)))) { TryBuild(kitDir, true, 0); n++; }
                }
            if (n == 0) Debug.Log("Bevelsmith: no UI Toolkit theme found under " + Root + ".");
        }

        /// <summary>Builds what is missing (or everything with `force`). Waits a few editor ticks for the font image to import.</summary>
        public static void TryBuild(string kitDir, bool force, int attempt)
        {
            string kit = Path.GetFileName(kitDir);
            if (!File.Exists(ThemePath(kitDir, kit))) return;
            string png = kitDir + "/Font/font.png";
            bool hasFontFiles = File.Exists(png) && File.Exists(kitDir + "/Font/font.fnt");
            if (hasFontFiles && AssetDatabase.LoadAssetAtPath<Texture2D>(png) == null)
            {
                if (attempt < 40) EditorApplication.delayCall += () => TryBuild(kitDir, force, attempt + 1);
                else Debug.Log("Bevelsmith: the font image of " + kit + " did not import; use Tools > Bevelsmith > Build UI Toolkit theme.");
                return;
            }
            bool changed = false;
            if (hasFontFiles)
            {
                string assetPath = FontAssetPath(kitDir, kit);
                bool stale = !File.Exists(assetPath)
                    || File.GetLastWriteTimeUtc(png) > File.GetLastWriteTimeUtc(assetPath)
                    || File.GetLastWriteTimeUtc(kitDir + "/Font/font.fnt") > File.GetLastWriteTimeUtc(assetPath);
                if (force || stale)
                {
                    FontAsset fa = BuildFont(kitDir, kit);
                    if (fa != null) { WriteFontUss(kitDir, kit); changed = true; }
                }
                else
                {
                    // Re-import resets Font.uss to its placeholder: rewrite it when it lacks the font definition.
                    string up = FontUssPath(kitDir, kit);
                    if (!File.Exists(up) || !File.ReadAllText(up).Contains("-unity-font-definition")) { WriteFontUss(kitDir, kit); changed = true; }
                }
            }
            if (force || !File.Exists(PanelSettingsPath(kitDir, kit))) changed |= BuildPanelSettings(kitDir, kit);
            if (changed)
            {
                AssetDatabase.SaveAssets();
                Debug.Log("Bevelsmith: built the UI Toolkit font and Panel Settings for " + kit + " in " + kitDir + "/" + Folder + ".");
            }
        }

        static void WriteFontUss(string kitDir, string kit)
        {
            string path = FontUssPath(kitDir, kit);
            string text = "/* Written by Bevelsmith after import: the kit's pixel font for the whole panel. */\n"
                + ":root {\n    -unity-font-definition: url(\"../Font/" + kit + " Pixel Font UITK.asset\");\n}\n";
            if (File.Exists(path) && File.ReadAllText(path) == text) return;
            File.WriteAllText(path, text);
            AssetDatabase.ImportAsset(path, ImportAssetOptions.ForceUpdate);
        }

        static bool BuildPanelSettings(string kitDir, string kit)
        {
            var theme = AssetDatabase.LoadAssetAtPath<ThemeStyleSheet>(ThemePath(kitDir, kit));
            if (theme == null) { Debug.LogWarning("Bevelsmith: could not load " + ThemePath(kitDir, kit) + "."); return false; }
            string path = PanelSettingsPath(kitDir, kit);
            var ps = AssetDatabase.LoadAssetAtPath<PanelSettings>(path);
            bool created = ps == null;
            if (created) ps = ScriptableObject.CreateInstance<PanelSettings>();
            ps.themeStyleSheet = theme;
            // One kit pixel = one screen pixel: whole-number scales keep pixels square (raise Scale to 2, 3... for bigger UI).
            ps.scaleMode = PanelScaleMode.ConstantPixelSize;
            ps.scale = 1f;
            ps.referenceSpritePixelsPerUnit = 100f;
            if (created) AssetDatabase.CreateAsset(ps, path);
            else EditorUtility.SetDirty(ps);
            return true;
        }

        // ------------------------------------------------------------------ the pixel font
        //
        // Like the TextMeshPro font (BevelsmithBuilder.BuildFont): a static, RASTER font asset whose glyph and character
        // tables come straight from font.fnt and whose atlas is a pixel-exact Alpha8 copy of font.png (Point filter), so
        // nothing is re-rasterised or smoothed. UI Toolkit draws it at its own size; the style sheet sets font-size to that.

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

        static SerializedProperty Prop(SerializedObject so, string path)
        {
            SerializedProperty p = so.FindProperty(path);
            if (p == null) throw new InvalidOperationException("the font asset has no field " + path);
            return p;
        }

        static FontAsset BuildFont(string kitDir, string kit)
        {
            string fntPath = kitDir + "/Font/font.fnt", pngPath = kitDir + "/Font/font.png";
            string assetPath = FontAssetPath(kitDir, kit);
            bool created = false;
            try
            {
                // The same import settings as the TextMeshPro font uses (the two builders share font.png).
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
                if (atlas == null) throw new InvalidOperationException("font.png did not load");

                int size = 7, lineHeight = 12, baseLine = 12;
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

                var fa = AssetDatabase.LoadAssetAtPath<FontAsset>(assetPath);
                if (fa != null)
                {
                    // Reuse the asset so its GUID (and every style sheet that points at it) stays intact.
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
                    fa = ScriptableObject.CreateInstance<FontAsset>();
                    fa.name = kit + " Pixel Font UITK";
                    AssetDatabase.CreateAsset(fa, assetPath);
                    created = true;
                }

                // UI Toolkit tints only single-channel (Alpha8) glyph atlases with the text colour; an RGBA atlas is drawn
                // as colour glyphs (always white for this font). So the atlas is an Alpha8 copy of font.png's alpha,
                // stored inside the font asset.
                Color32[] src = atlas.GetPixels32();
                var alphaAtlas = new Texture2D(atlas.width, atlas.height, TextureFormat.Alpha8, false)
                {
                    name = fa.name + " Atlas",
                    filterMode = FilterMode.Point,
                    wrapMode = TextureWrapMode.Clamp,
                };
                var a8 = new byte[src.Length];
                for (int i = 0; i < src.Length; i++) a8[i] = src[i].a;
                alphaAtlas.SetPixelData(a8, 0);
                alphaAtlas.Apply(false, false);
                AssetDatabase.AddObjectToAsset(alphaAtlas, fa);

                Shader shader = Shader.Find("Hidden/TextCore/Distance Field SSD");
                Material mat = null;
                if (shader != null)
                {
                    mat = new Material(shader) { name = fa.name + " Material" };
                    mat.SetTexture("_MainTex", alphaAtlas);
                    AssetDatabase.AddObjectToAsset(mat, fa);
                }

                var so = new SerializedObject(fa);
                SerializedProperty version = so.FindProperty("m_Version");
                if (version != null) version.stringValue = "1.1.0";
                Prop(so, "m_AtlasPopulationMode").intValue = 0; // Static
                Prop(so, "m_AtlasWidth").intValue = atlas.width;
                Prop(so, "m_AtlasHeight").intValue = atlas.height;
                Prop(so, "m_AtlasPadding").intValue = 0;
                Prop(so, "m_AtlasRenderMode").intValue = (int)GlyphRenderMode.RASTER;
                Prop(so, "m_FaceInfo.m_FamilyName").stringValue = kit;
                Prop(so, "m_FaceInfo.m_StyleName").stringValue = "Regular";
                Prop(so, "m_FaceInfo.m_PointSize").floatValue = size;
                Prop(so, "m_FaceInfo.m_Scale").floatValue = 1;
                Prop(so, "m_FaceInfo.m_UnitsPerEM").intValue = size;
                Prop(so, "m_FaceInfo.m_LineHeight").floatValue = lineHeight;
                Prop(so, "m_FaceInfo.m_AscentLine").floatValue = baseLine;
                Prop(so, "m_FaceInfo.m_CapLine").floatValue = size;
                Prop(so, "m_FaceInfo.m_MeanLine").floatValue = size;
                Prop(so, "m_FaceInfo.m_Baseline").floatValue = 0;
                Prop(so, "m_FaceInfo.m_DescentLine").floatValue = -(lineHeight - baseLine);
                Prop(so, "m_FaceInfo.m_TabWidth").floatValue = size;
                SerializedProperty atlases = Prop(so, "m_AtlasTextures");
                atlases.arraySize = 1;
                atlases.GetArrayElementAtIndex(0).objectReferenceValue = alphaAtlas;
                if (mat != null) Prop(so, "m_Material").objectReferenceValue = mat;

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
                SerializedProperty gt = Prop(so, "m_GlyphTable");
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
                    m.FindPropertyRelative("m_HorizontalBearingY").floatValue = baseLine - g.yo;
                    m.FindPropertyRelative("m_HorizontalAdvance").floatValue = g.adv;
                    SerializedProperty r = e.FindPropertyRelative("m_GlyphRect");
                    r.FindPropertyRelative("m_X").intValue = g.x;
                    r.FindPropertyRelative("m_Y").intValue = atlas.height - g.y - g.h; // bottom-left origin
                    r.FindPropertyRelative("m_Width").intValue = g.w;
                    r.FindPropertyRelative("m_Height").intValue = g.h;
                    e.FindPropertyRelative("m_Scale").floatValue = 1;
                    e.FindPropertyRelative("m_AtlasIndex").intValue = 0;
                }
                SerializedProperty ct = Prop(so, "m_CharacterTable");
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
                // Rebuild the lookup tables from the tables just written (not public API: called when present).
                MethodInfo read = typeof(FontAsset).GetMethod("ReadFontAssetDefinition", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                if (read != null && read.GetParameters().Length == 0) read.Invoke(fa, null);
                EditorUtility.SetDirty(fa);
                if (mat != null) EditorUtility.SetDirty(mat);
                AssetDatabase.SaveAssets();
                return fa;
            }
            catch (Exception e)
            {
                string why = e is TargetInvocationException && e.InnerException != null ? e.InnerException.Message : e.Message;
                Debug.Log("Bevelsmith: could not make the UI Toolkit pixel font for " + kit + " (" + why + "). UI Toolkit text uses Unity's default font.");
                if (created) AssetDatabase.DeleteAsset(assetPath);
                return null;
            }
        }
    }
}
#endif
