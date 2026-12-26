# Interactive PDA on animated HUD models

This optional single-player feature uses the existing PDA action, HUD item controller and PDA dialog. The map, task list, statistics, log, hints and cursor share a render target. The UI pass projects it onto the configured display corners, following the animated HUD bone. It works independently of SSFX and does not change saves, the inventory PDA, Lua bindings or the shared renderer vtable.

## Configuration

Build xrGame and the selected xrRender module together. Set enable_3d_pda in [items_animations] in the active configs/infernis_engine/engine_external.ltx and restart the game. It defaults to false. A valid 3D display automatically uses draw/holster animations. The older enable_pda_animations option controls the transition to the fullscreen dialog. The original fullscreen dialog is available when the option is off, a renderer lacks the optional export, or the HUD cannot be used.

    [items_animations]
    enable_pda_animations = true
    enable_3d_pda         = true
    pda_hud               = device_pda_hud

The built-in HUD section has coordinates for its wpn_body mesh. For GUNSLINGER Prototype, put the included Gunslinger_PDA directory in addons alongside the installed weapon pack. Its modular config selects the matching HUD and hand clips without overriding the switch. Alternatively, merge just the display coordinates and gestures into the existing device_pda_hud_gunslinger section and select that HUD in engine_external.ltx. No weapon pack files are included.

For other HUDs, set pda_screen_bone and pda_screen_tl, pda_screen_tr, pda_screen_br, pda_screen_bl in the selected HUD section. Use a convex display quad in bind-pose **mesh** coordinates in metres, starting at the upper left and following texture UVs clockwise. All four vertices must be rigidly weighted to the same bone. The HUD projects the mesh vertices with the render transform including the inverse bind matrix. The visible UI rectangle comes from the current PDA XML noise layer and close button.

Use the normal PDA key to open or close, or press Escape to close. Hold the right mouse button to bring the device closer. Use the left button for controls and drag, and the wheel for map zoom. The optional hand clips are anm_pda_focus_in, anm_pda_focus, anm_pda_focus_out, anm_pda_click, anm_pda_focus_click and anm_pda_walk. Omit aliases whose motions are absent. The existing animated item loader checks every declared alias before attaching the HUD.

## Integration checks

1. Open from a drawn weapon. Check that the weapon lowers, the hands draw the PDA and the live screen appears without a fullscreen flash.
2. Zoom and pan the map, select statistics and messages, and hold and release the right button. Check cursor alignment at the corners.
3. Close by key, power button and Escape. Reopen after each close. The original weapon and indicators should return after holstering.
4. Check 4:3 and widescreen, switch SSFX off and test with a previous renderer. The latter should use the existing 2D dialog.
5. Check interruption by a blowout and character death. Ensure the controller can release the hands and the PDA does not remain on screen.

The UI is composited after the HUD pass. Keep fingers and other opaque geometry clear of the glass, since the UI pass does not depth-test against the hands.
