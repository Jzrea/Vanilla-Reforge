//! English option tooltips mirrored from Reforge `Patch.str` (`TOOLTIP:*`) and
//! `OptionsMenuClassic.wnd` (`TOOLTIPTEXT`). Launcher copy uses Save instead of Accept.

fn adapt_launcher_copy(text: &str) -> String {
    text.replace("you press Accept", "you press Save")
        .replace("when you press Accept", "when you press Save")
        .replace("Applied when you Accept", "Applied when you press Save")
        .replace("Takes effect on Accept", "Takes effect when you press Save")
        .replace("Applies when you Accept", "Applies when you press Save")
        .replace("when you Accept", "when you press Save")
        .replace("you Accept", "you Save")
}

macro_rules! tip {
    ($s:expr) => {
        Some(adapt_launcher_copy($s))
    };
}

/// Tooltip for an Options.ini key or special control id (`footer:*`, `hotkey:*`).
pub fn for_control(id: &str) -> Option<String> {
    match id {
        "Monitor" => tip!(
            "The monitor the game plays on. The resolution list below holds the sizes this monitor can show. Applied when you press Save."
        ),
        "Resolution" => tip!(
            "Choose a screen resolution for your game. The higher the resolution, the slower the game may run. Disabled in borderless window mode, which always uses the monitor's native size."
        ),
        "WindowMode" => tip!(
            "Fullscreen covers the monitor at the resolution above, scaled up to it when smaller, and steps aside on alt-tab. Borderless always draws at the monitor's own resolution and stays put behind other windows."
        ),
        "FullscreenScaling" => tip!(
            "How fullscreen fills a monitor whose shape your resolution does not have, such as 1920x1080 on a 1920x1200 screen or 1024x768 on a widescreen. Stretch fills every pixel; the other keeps the picture's proportions with black bars."
        ),
        "VSync" => tip!(
            "Holds the picture to the monitor so it does not tear. Off, the picture runs as fast as the machine draws. Applied when you press Save."
        ),
        "FrameRateLimit" => tip!(
            "The most pictures a second the game draws, in a match and in the menus. A lower limit keeps the graphics card cooler and quieter and does not slow the game down. Off runs a match as fast as the machine draws and holds the menus at 60."
        ),
        "ShowFPS" => tip!(
            "Shows how many pictures a second the game is drawing, in the top left corner, in menus and in a match."
        ),
        "Gamma" => tip!("Adjust the brightness of the game."),
        "StructureCollapse" => tip!(
            "A destroyed building sinks into the ground under the blast instead of vanishing in one frame, or swapping to its rubble in one. Only your picture changes: it blocks nothing, nothing in the game reads it, and other players see their own setting. Direct3D 11 only, and off under Classic Graphics."
        ),
        "SmoothMotion" => tip!(
            "Smooth camera motion between frames instead of snapping. Applies when you press Save."
        ),
        "HeatHaze" => tip!("Heat shimmer above hot ground and vehicles. Applies when you press Save."),
        "GroundFoliage" => tip!(
            "Grass, bushes, ferns and stones grow on the ground and sway in the breeze with the trees. Looks only: units walk through it. Direct3D 11 only, and off under Classic Graphics. Applies when you press Save."
        ),
        "SunShafts" => tip!(
            "Low sunlight falls in bands through the dust between buildings and trees, and the air glows a little toward the sun. Strongest at morning and evening. Direct3D 11 only, and off under Classic Graphics. Applies when you press Save."
        ),
        "MenuTransitionSpeed" => tip!(
            "How fast menus slide and fade. Applies when you press Save."
        ),
        "DetailedModels" => tip!(
            "The rebuilt units and buildings, for the Reforged picture, when you downloaded them. They change only what you see: you play with anyone, whether they have them or not. Untick it for a higher frame rate in big battles. Takes effect the next time the game starts."
        ),
        "HDTextures" => tip!(
            "Every texture and ground tile at twice the detail, for the Reforged picture, when you downloaded them. They change only what you see: you play with anyone, whether they have them or not. Untick it on a card short of video memory. Takes effect the next time the game starts."
        ),
        "FullDetailAtDistance" => tip!(
            "The rebuilt units and buildings swap to lighter versions as they get small on the screen. Tick it to draw every one at full detail however far the camera is, at some cost to the frame rate in big battles. Applies when you press Save."
        ),
        "Ragdoll" => tip!(
            "A soldier who dies goes limp and falls the way the shot or the blast pushed him, instead of playing his death animation. Looks only: where the body lies and when it goes are the same either way, and other players see their own setting. Off under Classic Graphics. Applies to the next death when you press Save."
        ),
        "StaticGameLOD" | "GraphicsQuality" => tip!(
            "Overall picture quality versus speed. Presets fill in many boxes; the slider and Custom tweak them further. Takes effect the next time the game starts."
        ),
        "TextureReduction" => tip!(
            "How much texture detail is loaded. Lower settings use less video memory. Takes effect the next time the game starts."
        ),
        "DynamicLOD" => tip!(
            "Never drop distant model detail during play, even when the frame rate struggles. Checked means DynamicLOD is off."
        ),
        "ClassicGraphics" => tip!(
            "The game as it looked in 2003: its own textures and ground, the old hard shadows, no bump detail and no glow or sharpening. The game opens this way. Untick it for the Reforged picture: the High preset fills in the boxes, and you can move the slider from there. Takes effect the next time the game starts."
        ),
        "MSAA" => tip!(
            "Smooths the stair steps along model edges. Only the Direct3D 9 renderer uses it: the default renderer smooths edges on its own and ignores this setting. A level your card does not offer drops to the highest one it does. Applies the next time the game starts."
        ),
        "TextureFilter" => tip!("How textures are filtered when seen at a sharp angle."),
        "Anisotropy" => tip!("Sharpens textures on slopes and at a distance. Higher values cost more on the graphics card."),
        "MapLight" => tip!("Sky and ground contribute light to the scene."),
        "TeamGlow" => tip!("Units glow subtly in their team color."),
        "Atmosphere" => tip!("Haze and aerial perspective between you and distant hills."),
        "LightingStyle" => tip!("How harsh or soft the battlefield lighting appears."),
        "Bloom" => tip!(
            "How hard fire, explosions, muzzle flashes and lasers burn and how far their light spills over what is around them. Buildings, the sky, snow and sand never glow. Off is the look the artwork was painted for. The Direct3D 9 renderer gets a softer version, and under Classic Graphics only the laser halos follow it."
        ),
        "UseLightMap" => tip!("Light patterns painted on the ground tiles."),
        "HeatEffects" => tip!("Warm lighting and haze near fires and explosions."),
        "WaterStyle" => tip!("Modern versus classic water appearance."),
        "CloudStyle" => tip!("How clouds are drawn over the map."),
        "ShadowQuality" => tip!("Detail and distance of cast shadows."),
        "UseShadowVolumes" => tip!("Units and buildings cast real-time shadows."),
        "UseShadowDecals" => tip!("Flat decals under units where artists did not paint a shadow."),
        "UseCloudMap" => tip!("Clouds cast moving shadows on the battlefield."),
        "UseShadowVolumesForSkins" => tip!(
            "Soldiers and the other animated models cast real shadows too. Needs Cast Shadows. Applies from the next map."
        ),
        "ShadowsForProjectiles" => tip!(
            "Missiles and bombs the artists gave no shadow get one on the ground. Applies from the next map."
        ),
        "ShadowsForProps" => tip!(
            "Fences, rubbish and shrubs, which the original drew with no shadow at all, get one. Applies from the next map."
        ),
        "ShadowsForParticles" => tip!(
            "Big clouds of smoke and dust lay a soft shadow on the ground under them. Applies when you press Save."
        ),
        "VolumetricSmokeShadows" => tip!("Smoke volumes cast soft shadows on the ground."),
        "ShowTrees" => tip!("Trees and bushes on the map."),
        "ShowSoftWaterEdge" => tip!("Softer shorelines where water meets land."),
        "WaterFoam" => tip!("Foam along wave crests and shores."),
        "GroundMarks" => tip!("Scorch marks and tracks left by battle."),
        "HemiAmbient" => tip!("Sky and ground bounce light into shadows."),
        "AmbientOcclusion" => tip!("Soft contact shadows in corners and creases."),
        "InternalHdr" => tip!("HDR tone mapping for bright explosions and sun."),
        "ExtraAnimations" => tip!("Scaffolding and other extra building animations."),
        "TreeSway" => tip!("Trees sway in the wind."),
        "BuildingOcclusion" => tip!("Show units standing behind buildings."),
        "MaxParticleCount" => tip!("Upper limit on particles alive at once."),
        "Smoke" => tip!(
            "How long smoke hangs in the air and how dense it looks. 175 of the game's 1088 effects are smoke. Very Thick cost 0.7 ms a frame over a burning column when it was measured. Takes effect the next time the game starts."
        ),
        "ParticleBounce" => tip!(
            "Sparks, debris and the other particles land and bounce on the terrain instead of falling through it. Takes effect the next time the game starts."
        ),
        "SmokeFireLighting" => tip!("Smoke near fire is lit by that fire."),
        "Firelight" => tip!("Fires cast orange light on nearby surfaces."),
        "DebrisTrails" => tip!("Explosion debris leaves trails in the air."),
        "Weather" => tip!("Rain and other weather on supported maps."),
        "WaterSplashes" => tip!("Splashes when shots and shells hit water."),
        "WaterFftResolution" => tip!("Detail of simulated water waves."),
        "WaterRefractionQuality" => tip!("How sharply underwater and shoreline refraction is drawn."),
        "MapAwareWaveHeading" => tip!("Waves align with shoreline direction on each map."),
        "UnderwaterClarity" => tip!("How far you can see under the water surface."),
        "WaterReflectionEnabled" => tip!("Reflect the sky and units in water."),
        "WaterReflection" => tip!("Quality of reflections on water."),
        "WaterReflectionDetail" => tip!("Fine detail in water reflections."),
        "MasterVolume" => tip!(
            "Turns the whole game up or down: music, effects, voices, ambience and movies. The other sliders keep the mix, this one sets how loud the mix is."
        ),
        "SFXVolume" => tip!("Gunfire, explosions, engine noise and other battle sounds."),
        "VoiceVolume" => tip!("Unit replies and mission briefing voices."),
        "MusicVolume" => tip!("Menu and in-game music."),
        "AmbientVolume" => tip!(
            "Birds, wind, water and the hum of a town. Sound FX no longer moves these, so the battle can stay loud while the world around it stays quiet."
        ),
        "DynamicMusic" => tip!(
            "In a skirmish or online match the music answers the battle: one of your side's calmer tracks while nothing happens, a harder one once guns fire near the camera or at your forces, and back to calm a few seconds after the fight ends. Off leaves the music as the original game played it."
        ),
        "AudioDevice" => tip!(
            "The speakers or headphones the game plays through. Default follows Windows and moves with it when you plug in a headset. Applied when you press Save."
        ),
        "SpeakerType" => tip!(
            "How the battlefield's sounds are placed around you. Headphones give each ear its own timing and tone, so a sound behind or beside you is heard there. 5.1 and 7.1 spread them over surround speakers; on Linux and macOS they play as stereo. Applied when you press Save."
        ),
        "MuteInBackground" => tip!(
            "Silences the game while another window has the focus. Off keeps it playing behind a browser or on a second monitor."
        ),
        "LegacySound" => tip!(
            "The original game's sound: no pitch bend on passing sounds, no Aurora sonic boom, no cap on battle sounds or unit replies, no limiter, no map ambience and no music following the fight. Master volume, the device and the speakers still apply. Takes effect at once."
        ),
        "ScrollFactor" => tip!(
            "How fast the camera pans: at the screen edge, on the arrow keys and while you drag with the right mouse button. The mouse wheel has its own Zoom Speed. Takes effect when you press Save."
        ),
        "ZoomSpeed" => tip!(
            "How far one turn of the mouse wheel moves the camera in or out. At 100 it moves as far as in the original game. Takes effect when you press Save."
        ),
        "IsometricCamera" => tip!(
            "The battlefield seen from far off, so a unit is the same size at the top of the screen as at the bottom. You still turn and zoom the camera."
        ),
        "WheelZoomToCursor" => tip!(
            "The wheel zooms towards whatever the cursor is over instead of the middle of the screen."
        ),
        "OpenAtMaxZoom" => tip!(
            "A match opens with the camera as far out as the wheel goes. Off, it opens close in, at the height the original game used."
        ),
        "CameraSnapTo45" => tip!(
            "Rotating the camera clicks to the eight 45 degree headings instead of stopping anywhere. Hold Shift while turning to get the other behaviour for that turn."
        ),
        "EdgeScrollInWindowedMode" => tip!(
            "Retail refuses to scroll from the screen edge in windowed mode. Turn this on to get it back on a second monitor or in borderless."
        ),
        "CameraShake" => tip!(
            "Blasts shake the camera. A nuke or a big building coming down nearby kicks it hard for a moment. Untick to keep the view still. Applies when you press Save."
        ),
        "DragTolerance" => tip!(
            "How many pixels the mouse may move with a button held before a click becomes a drag. Raise it if selection boxes start by accident, lower it if drags read as clicks."
        ),
        "BuildGrid" => tip!("Snap new buildings to a grid."),
        "BuildSnapTo45" => tip!("Building placement snaps rotation to 45 degree steps."),
        "BuildSnapToNeighbour" => tip!("Snap new structures to nearby buildings."),
        "BuildNudge" => tip!("Nudge a placement that is blocked by a small overlap."),
        "BuildWithoutWorker" => tip!(
            "With nothing selected the command bar shows your workers' buildings, and the idle worker nearest the spot goes to build. Off, the bar stays empty until you select a worker, as in 2003."
        ),
        "FormationDrag" => tip!(
            "Dragging with a move, attack move or guard order armed spreads the units along the line you draw."
        ),
        "ChromaLighting" => tip!("Razer Chroma lighting for supported peripherals."),
        "HudLayout" => tip!("Arrangement of command bar and side panels."),
        "HudWidth" => tip!("Width of the command bar."),
        "ShowNetBox" => tip!("The info box with selection details."),
        "MinimapSize" => tip!("Size of the minimap."),
        "HitFlash" => tip!("Brief flash when your units are hit."),
        "DamageNumbers" => tip!("Floating numbers when damage is dealt."),
        "IdleWorkerCamera" => tip!("Double-clicking the idle-worker icon jumps the camera to that worker."),
        "HealthBars" => tip!("How health bars are drawn over units."),
        "HealthBarColors" => tip!("Green-to-red versus player-color health bars."),
        "PlayerColors" => tip!("How strongly units are tinted with player colors."),
        "OrderLines" => tip!("Lines showing move and attack orders."),
        "AircraftAltitudeLine" => tip!("Line showing an aircraft's altitude."),
        "SelectionOutlines" => tip!("Outline around selected units."),
        "EmptyBuildingPips" => tip!("Show empty slots on buildings that can garrison units."),
        "MissionGameSpeed" => tip!("Default game speed in single-player missions."),
        "TextLanguage" => tip!("Language used for menus and in-game text."),
        "SaveCameraInReplays" => tip!("Record your camera in saved replays."),
        "UseCameraInReplays" => tip!("Follow the recorded camera when watching a replay."),
        "DrawScrollAnchor" => tip!("Show the point the camera scrolls around."),
        "MoveScrollAnchor" => tip!("Move the scroll anchor when panning."),
        "OnlineIPAddress" => tip!("Address used for online play when set explicitly."),
        "LANIPAddress" => tip!("Address advertised on the local network."),
        "FirewallPortOverride" => tip!("Override the port used for firewall hole punching."),
        "HTTPProxy" => tip!("HTTP proxy server for online services, if required."),
        "SendDelay" => tip!("For firewall users only (see the manual)."),
        "footer:defaults" => tip!("Restore the default settings shown when Options opened."),
        "footer:discard" => tip!("Leave Options without saving your changes."),
        "footer:save" => tip!("Confirm your changes and write Options.ini."),
        "hotkey:change" => tip!(
            "Wait for a new key for the selected command or button. A double-click does the same."
        ),
        "hotkey:clear" => tip!("Take the key off the selected command or button (NO KEY)."),
        "hotkey:default" => {
            tip!("Put back the game's own key (GAME'S KEY). Keys are written when you press Save.")
        }
        _ => None,
    }
}