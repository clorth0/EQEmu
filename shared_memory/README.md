This program writes the shared-memory files that world and zone map.

World and zone do not regenerate those files when they boot. Run this program after a change to the source tables or to the mapped layout. A deployment may also run it on every boot. That choice belongs to the deployment. Nothing in this tree starts `shared_memory` when world or zone starts.

The output directory is `server.directories.shared_memory` in `eqemu_config.json`. The default is `shared/`. If that directory is missing, the program creates it.

With no arguments the program loads items, spells, and skill caps. That full run writes `shared/skill_caps` (under the configured directory). [PR #13](https://github.com/clorth0/EQEmu/pull/13) added that file. There is no argument that selects skill caps alone. `items` or `spells` turns the full load off, so those runs do not write skill caps.

Arguments are compared case-insensitively. A token that is not `items`, `spells`, or `-hotfix=<name>` is ignored. Ignored tokens do not select a table. `base_data`, `factions`, `loot`, and `all` are not commands, and neither is a skill-caps argument. If every argument is ignored, the run is still a full load.

    shared_memory

Writes items, spells, and `shared/skill_caps`.

    shared_memory items

Writes items only.

    shared_memory spells

Writes spells only.

    shared_memory items spells

Writes items and spells. Skill caps are skipped.

    shared_memory -hotfix=<name>

Sets the hotfix name and turns the full load on, so this writes items, spells, and `shared/skill_caps`. The skill-caps file has no hotfix prefix. Items and spells are loaded with that hotfix name. Arguments are applied left to right. A later `items` or `spells` turns the full load off again, and skill caps are then skipped. A later `-hotfix=<name>` turns the full load back on.
