// Bevelsmith: marks a control as clickable for BevelsmithCursor, which then shows the kit's hover (hand) cursor while
// the mouse is over it and the pressed cursor while it is held down. The prefabs have it on every clickable control;
// add it to your own buttons the same way (same object as the Button, Toggle, Slider ...).
#if BEVELSMITH_UGUI
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

namespace Bevelsmith
{
    public class BevelsmithCursorTarget : MonoBehaviour,
        IPointerEnterHandler, IPointerExitHandler, IPointerDownHandler, IPointerUpHandler
    {
        // Every target under the pointer: uGUI sends enter/exit to nested targets too (a dropdown item inside a dropdown),
        // so a single "current" field would flip back to the normal cursor while still over the outer control.
        static readonly HashSet<BevelsmithCursorTarget> Over = new HashSet<BevelsmithCursorTarget>();
        static BevelsmithCursorTarget pressedTarget;

        Selectable selectable;

        // Unity 6 can enter Play mode without reloading scripts, so static state from the last session must be cleared.
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.SubsystemRegistration)]
        static void ResetStatics()
        {
            Over.Clear();
            pressedTarget = null;
            Publish();
        }

        void OnEnable() { selectable = GetComponent<Selectable>(); }

        void OnDisable()
        {
            Over.Remove(this);
            if (pressedTarget == this) pressedTarget = null;
            Publish();
        }

        void Update()
        {
            // A control can become disabled while the pointer rests on it; refresh so the hand goes away.
            if (Over.Contains(this) || pressedTarget == this) Publish();
        }

        bool Clickable() { return selectable == null || selectable.IsInteractable(); }

        public void OnPointerEnter(PointerEventData e) { Over.Add(this); Publish(); }
        public void OnPointerExit(PointerEventData e) { Over.Remove(this); Publish(); }
        public void OnPointerDown(PointerEventData e) { if (Clickable()) pressedTarget = this; Publish(); }
        public void OnPointerUp(PointerEventData e) { if (pressedTarget == this) pressedTarget = null; Publish(); }

        static void Publish()
        {
            bool over = false;
            foreach (BevelsmithCursorTarget t in Over)
                if (t != null && t.Clickable()) { over = true; break; }
            BevelsmithCursor.PointerOverControl = over;
            // A held slider handle keeps the pressed cursor while it is dragged off the control, like the editor.
            BevelsmithCursor.PointerPressed = pressedTarget != null;
        }
    }
}
#endif
