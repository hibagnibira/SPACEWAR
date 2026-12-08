// Bevelsmith: gives a button, tab or toggle label its kit text colour for each state (normal, hover, pressed,
// disabled). Put it on the same object as the Selectable (Button, Toggle ...). The prefabs have it already, with
// the colours of the kit baked in.
#if BEVELSMITH_UGUI && BEVELSMITH_TMP
using TMPro;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

namespace Bevelsmith
{
    [ExecuteAlways]
    public class BevelsmithTextColors : MonoBehaviour,
        IPointerEnterHandler, IPointerExitHandler, IPointerDownHandler, IPointerUpHandler, ISelectHandler, IDeselectHandler
    {
        public TMP_Text label;
        public Color normal = Color.white, hover = Color.white, pressed = Color.white, disabled = Color.gray;
        /// <summary>Optional: the colour while a Toggle on this object is on (tabs: the selected tab's own art needs its own colour).</summary>
        public bool hasOn;
        public Color on = Color.white;
        /// <summary>Optional (tabs): while the Toggle is off, the label is centred in the part of the tab below offDrop units,
        /// because the non-selected tab art is drawn that much lower (it moves down half of it). Works through the top padding of
        /// the HorizontalLayoutGroup on this object, so the layout keeps placing it.</summary>
        public bool moveLabelWhenOff;
        public int offDrop;

        bool over, down, selected;
        Selectable selectable;
        Toggle toggle;

        void OnEnable() { selectable = GetComponent<Selectable>(); toggle = GetComponent<Toggle>(); Refresh(); }
        void OnDisable() { over = down = selected = false; Refresh(); }
        void Update() { Refresh(); }

        public void OnPointerEnter(PointerEventData e) { over = true; Refresh(); }
        public void OnPointerExit(PointerEventData e) { over = false; down = false; Refresh(); }
        public void OnPointerDown(PointerEventData e) { down = true; Refresh(); }
        public void OnPointerUp(PointerEventData e) { down = false; Refresh(); }
        public void OnSelect(BaseEventData e) { selected = true; Refresh(); }
        public void OnDeselect(BaseEventData e) { selected = false; Refresh(); }

        /// <summary>The colour for the current state.</summary>
        public Color Current()
        {
            if (selectable != null && !selectable.IsInteractable()) return disabled;
            if (hasOn && toggle != null && toggle.isOn) return on;
            if (down) return pressed;
            return over || selected ? hover : normal;
        }

        void Refresh()
        {
            if (label == null) return;
            Color c = Current();
            if (label.color != c) label.color = c;
            if (!moveLabelWhenOff || toggle == null) return;
            var row = GetComponent<HorizontalLayoutGroup>();
            if (row == null) return;
            int top = toggle.isOn ? 0 : offDrop;
            if (row.padding.top == top) return;
            row.padding = new RectOffset(row.padding.left, row.padding.right, top, row.padding.bottom);
            LayoutRebuilder.MarkLayoutForRebuild((RectTransform)transform);
        }
    }
}
#endif
