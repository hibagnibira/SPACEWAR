# SPACEWAR — UML Class Diagrams

PlantUML class diagrams describing the **actual** architecture of the
SPACEWAR codebase (`src/*.h` / `src/*.cpp`). Generated for documentation
only — no game code was changed to produce them.

## Diagrams

| File | Diagram | Scope |
|------|---------|-------|
| `01-architecture.puml` | `SPACEWAR — Architecture Overview.svg` | Composition root (`Game`), all owned entities, screen overlays, shared services, namespaces, and enums. |
| `02-player-combat.puml` | `SPACEWAR — Player & Combat.svg` | `Player` (movement, weapons 1–4, shields, health, FX pools, audio), `Bullet`, `EnemyProjectile`, `Bomb`, `ProjectileSkin`, `ProjectileImpact`, `UnlockProgress`. |
| `03-enemies.puml` | `SPACEWAR — Enemies.svg` | `Enemy` (Type 1), `EnemyInterceptor` (Type 2), `EnemyBomber` (Type 3), `Boss`, shared `FollowSteering` / `EnemyShipVisual` components, volley model. |
| `04-world-pickups.puml` | `SPACEWAR — World.svg` | `SpaceBackground`, `ChunkRand` / `GalaxyField` namespaces, `Asteroid`, pickups (`HealingStone`, `Wave4Stone`, `MagnetStone`, `TeleportGalaxy`), transport/FX state. |
| `05-ui-audio.puml` | `SPACEWAR — Menus.svg` | `MainMenu`, `PauseMenu`, `OptionsPanel`, `ScorePanel`, `RedeemScreen`, `GameOverMenu`, `VictoryMenu`, `UiKit`, `HighScore`, `GameSettings`, `MusicDirector`, `AssetLoader`. |

## Reading the diagrams

- **Solid diamond (`*--`)** — value composition: the owner holds the
  object by value or via `std::vector` / `std::unique_ptr` and controls
  its lifetime (e.g. `Game *-- Player`).
- **Open diamond (`o--`)** — aggregation: `Game` holds `W3EnemySlot`
  roster records which in turn own enemies via `std::unique_ptr`.
- **Dashed arrow (`..>`)** — dependency / association: borrowed
  (non-owning) pointers, enums, free-function services, or read-only
  access (e.g. `EnemyProjectile` holds a non-owning `ProjectileSkin*`,
  `Player` queries `UnlockProgress` through a const pointer).
- **`friend class Game`** — several entity classes grant `Game` direct
  private access instead of exposing getters; shown as `..>` notes.
- Nested C++ enums are drawn as top-level UML enums. Where several
  classes have same-named nested enums (e.g. `Action`, `Result`,
  `Panel`), they are prefixed with the owner name
  (`MainMenuAction`, `PauseMenuPanel`, …) to avoid collisions.
- Header-only namespaces (`AssetLoader`, `ChunkRand`, `GalaxyField`)
  and the `UiKit` singleton are shown as `<<(namespace)>>` /
  ordinary classes with `{static}` methods, since they contain only
  free/inline functions.
- FX particle pools declared as private structs inside `Game.h` /
  `Player.h` are listed as grouped members rather than separate classes.

## Regenerating

Requires Java and the PlantUML jar:

```sh
# download once (or point at any plantuml.jar you already have)
curl -L -o plantuml.jar https://github.com/plantuml/plantuml/releases/latest/download/plantuml.jar

cd docs/uml
java -jar plantuml.jar -tsvg *.puml     # SVG output (next to sources)
java -jar plantuml.jar -tpng *.puml     # or PNG output
```

All five `.puml` files compile without errors under PlantUML
1.2025.6. Edit the `.puml` sources and re-run the command to regenerate
the SVGs.

## Coverage notes / limitations

- `GameFX.cpp` and `PlayerFX.cpp` contain no classes — they are split
  implementation files of `Game` and `Player` (private FX methods), so
  they appear as members of those classes.
- `main.cpp` is represented as `main_entry_point` (it is a function,
  not a class).
- Compile-time tuning constants (`constexpr float …`) are documented in
  notes rather than as class members.
- raylib types (`Vector2`, `Texture2D`, `Camera2D`, `Sound`, `Music`,
  `Shader`, `RenderTexture2D`) are external and shown as attribute types
  only.
