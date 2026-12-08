// Bevelsmith: names the fix when the shared scripts in Assets/Bevelsmith stop compiling (Editor only).
//
// Every kit's package carries the same shared scripts (Assets/Bevelsmith/Editor and Runtime). A package made with an older
// Bevelsmith, imported after a newer kit, puts its older copies over the newer ones, and the newer kit's code then no longer
// compiles. This file is its own assembly with no references, so it keeps working while the other Bevelsmith scripts do not,
// and says in the Console how to repair the project: import the newest kit's package again.
using System;
using UnityEditor;
using UnityEditor.Compilation;
using UnityEngine;

namespace Bevelsmith
{
    [InitializeOnLoad]
    static class BevelsmithScriptGuard
    {
        const string Fix = "Bevelsmith: the shared Bevelsmith scripts no longer fit together (most likely a kit made with an older Bevelsmith was imported after a newer one). To repair the project, import the newest Bevelsmith kit's package again (Assets > Import Package > Custom Package).";
        static bool said;

        static BevelsmithScriptGuard()
        {
            CompilationPipeline.compilationStarted += _ => said = false;
            CompilationPipeline.assemblyCompilationFinished += Finished;
        }

        static void Finished(string assembly, CompilerMessage[] messages)
        {
            if (said || !System.IO.Path.GetFileName(assembly).StartsWith("Bevelsmith.", StringComparison.Ordinal)) return;
            foreach (CompilerMessage m in messages)
            {
                if (m.type != CompilerMessageType.Error) continue;
                string file = (m.file ?? "").Replace('\\', '/');
                if (!file.StartsWith("Assets/Bevelsmith/", StringComparison.Ordinal)) continue;
                said = true;
                Debug.LogError(Fix);
                return;
            }
        }
    }
}
