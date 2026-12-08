extends Control

# Every control the theme styles, and every type variation (set in each node's Theme Type Variation property).
# The first button has the focus frame and a dialog is open, so both show. Open this scene and press F6.

func _ready() -> void:
	# A bigger screen than the game's, so everything fits.
	get_tree().root.content_scale_size = Vector2i(640, 360)
	%Focused.grab_focus()
	%Items.select(1)
	var tree: Tree = %Quests
	var root := tree.create_item()
	var quests := tree.create_item(root)
	quests.set_text(0, "Quests")
	for quest in ["Find the key", "Fix the bridge"]:
		tree.create_item(quests).set_text(0, quest)
	var map := tree.create_item(root)
	map.set_text(0, "Old map")
	tree.create_item(map).set_text(0, "North")
	map.collapsed = true
	quests.get_child(0).select(0)
	# Open the dropdown's list too (it appears over the page).
	if "--open-dropdown" in OS.get_cmdline_user_args():
		%Mode.show_popup.call_deferred()
