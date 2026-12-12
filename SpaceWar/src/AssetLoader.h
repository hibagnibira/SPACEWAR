// ----------------------------------------------------------------------------
// AssetLoader.h — shared asset-path resolution and resource loading
//
// Every runtime asset lives under assets/ in the repository, but the
// working directory differs between a normal run (project root) and
// the Visual Studio debugger (x64/Debug). All loaders therefore try
// "assets/<rel>" first and fall back to "../../assets/<rel>" — this
// header is the single implementation of that rule, replacing the
// per-file copies that used to live in anonymous namespaces.
//
// Header-only on purpose: the helpers are tiny, used by ~15
// translation units, and inlining avoids adding a new .cpp to the
// project for a few FileExists checks. Parameters are std::string so
// both string literals and std::string call sites work unchanged.
// ----------------------------------------------------------------------------
#pragma once

#include "raylib.h"

#include <string>

namespace AssetLoader
{
    // Resolve relPath (e.g. "waves/storyline asset.png") to the first
    // existing on-disk path: "assets/<rel>", then "../../assets/<rel>".
    // Returns an empty string when neither exists.
    inline std::string ResolvePath(const std::string& relPath)
    {
        const std::string rootPath = std::string("assets/") + relPath;
        if (FileExists(rootPath.c_str()))
        {
            return rootPath;
        }
        const std::string debugPath = std::string("../../") + rootPath;
        if (FileExists(debugPath.c_str()))
        {
            return debugPath;
        }
        return {};
    }

    // Texture variant: loads and returns the texture, or an empty
    // Texture2D (id == 0) when the file cannot be found/loaded.
    inline Texture2D TryLoadTexture(const std::string& relPath)
    {
        const std::string path = ResolvePath(relPath);
        if (path.empty())
        {
            return {};
        }
        return LoadTexture(path.c_str());
    }

    // Out-param variant for callers that must distinguish "missing"
    // from a loaded texture and keep their own failure handling.
    inline bool TryLoadTexture(const std::string& relPath, Texture2D& out)
    {
        const std::string path = ResolvePath(relPath);
        if (path.empty())
        {
            return false;
        }
        out = LoadTexture(path.c_str());
        return out.id != 0;
    }

    // Sound variant — same resolution rule.
    inline Sound TryLoadSound(const std::string& relPath)
    {
        const std::string path = ResolvePath(relPath);
        if (path.empty())
        {
            return {};
        }
        return LoadSound(path.c_str());
    }

    // Music-stream variant — same resolution rule.
    inline Music TryLoadMusic(const std::string& relPath)
    {
        const std::string path = ResolvePath(relPath);
        if (path.empty())
        {
            return {};
        }
        return LoadMusicStream(path.c_str());
    }
}
