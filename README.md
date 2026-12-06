# mod-feats

**[Open the talent calculator](https://undeadrogue.github.io/mod-feats/calculator/)** to browse every class's
feats and plan a build.

mod-feats attempts to address the issue of being forced to pick dps/healing/tanking talents over utility talents and
lets you get hold of some of the more fun/situational ones you never got to play around with.

It adds a **Feats** tab next to Talents and Glyphs: three rows of optional utility abilities per class, one pick per
row, in the style of Mists of Pandaria's talent rows.

**Feats live alongside your talents; they don't replace them.** You keep the full WotLK talent trees and spend every
talent point exactly as before. Feats are an extra, separate set of choices on top of your build, so taking one never
costs you a talent.

### Why?

WotLK talent trees look like a choice but are prescriptive: everyone in a spec takes the same points, and the fun
utility talents lose to the mandatory damage ones and they never get chosen. This puts them back. It doesn't directly
help with your DPS, HPS or Tanking, by design.

mod-feats keeps the talent trees and adds a separate layer of choices, for utility only, on top of them. This was the
design behind the MoP talent rows, but MoP replaced the trees with them; here you get both. (Even Blizzard said they
never quite got it right.)

- **3 rows per class, 3 feats per row, one pick per row**, unlocked at levels 40, 60 and 80 (55 for death knights'
  first row). Rows are data: their count, levels and names are configurable.
- **Utility, not throughput.** Feats are movement, crowd control, defensive and quality-of-life abilities. Many are
  WotLK utility talents that nobody could afford because the points had to go into damage. Those few talents move out
  of the trees into feats and their points are refunded, so you spend those points elsewhere in the trees and still
  get the utility from a feat. Everything else in the trees is untouched.
- **Blizzard's own designs and numbers.** New feats use the spell and the final tuning Blizzard shipped for them, in
  3.3.5a terms. Abilities that already exist in WotLK keep their WotLK version; nothing is duplicated.
- **Bots.** If mod-playerbots is installed, bots fill their rows from a per-spec preference table.


## Basic principles of what became feats

1. Use Blizzard's balancing: If MoP moved an existing (non-damage, non-healing, non-tanking) wotlk talent/ability out of a tree and made it available to every spec it is available to every spec here, unless another talent depends on it being picked first.
2. If a wotlk utility talent was not part of either a cookie cutter PvE or PvP build it is migrated over to a feat
3. Where there weren't enough existing wotlk talents, talents from MoP or cata were used instead


## Feats

`*` = a WotLK talent moved out of its tree into the feat (unchanged effect, points refunded).

| Class | Row 1 (level 40) | Row 2 (level 60) | Row 3 (level 80) |
|---|---|---|---|
| Warrior | Relentless Charge / Heroic Leap / Enraged Speed | Piercing Howl* / Staggering Shout / Impending Victory | Second Wind* / Improved Spell Reflection* / Safeguard* |
| Paladin | Pursuit of Justice* / Long Arm of the Law / Speed of Light | Improved Hammer of Justice* / Evil is a Point of View / Burden of Guilt | Clemency / Acts of Sacrifice / Pure of Heart* |
| Hunter | Pathfinding* / Posthaste / Improved Aspect of the Monkey* | Narrow Escape / Improved Concussive Shot* / Counterattack* | Trap Launcher / Spirit Bond* / Deflection* |
| Rogue | Camouflage* / Heightened Senses* / Sleight of Hand* | Cloak and Dagger / Shadowstep* / Burst of Speed | Deadened Nerves* / Cheat Death* / Enveloping Shadows* |
| Priest | Body and Soul* / Phantasm / Martyrdom* | Dominate Mind / Holy Word: Chastise / Cowering Scream | Absolution* / Desperate Prayer* / Angelic Bulwark |
| Death Knight | Death's Advance / Conversion / Acclimation* | Asphyxiate / Chilblains* / Vendetta* | Lichborne* / Anti-Magic Zone* / Purgatory |
| Shaman | Spirit Walk / Totemic Projection / Improved Reincarnation* | Earthgrab / Frozen Power* / Windwalk Totem | Nature's Guardian* / Guardian Totems* / Anticipation* |
| Mage | Blazing Speed* / Alter Time / Momentum | Ice Ward / Ring of Frost / Frostjaw | Greater Invisibility / Frozen Core* / Burning Determination* |
| Warlock | Burning Rush / Improved Curse of Weakness* / Soul Harvest | Blood Horror / Trembling Fear / Shadowfury* | Unbound Will / Improved Succubus* / Unending Resolve |
| Druid | Displacer Beast / Skull Bash / Stampeding Roar | Mighty Bash / Typhoon* / Mass Entanglement | Soothe / Renewal / Faerie Swarm |

Notable rules:

- **Movement speed does not stack past WotLK's.** No class moves faster than it can in 3.3.5a; speed feats use the
  "highest wins" aura or cap with the existing effects.
- **Nothing after Mists of Pandaria.** Every feat is a WotLK talent, a MoP talent or glyph, or a Cataclysm/MoP
  ability every spec learned. Abilities Cataclysm already had keep their Cataclysm cooldown (Heroic Leap 1 min, Skull
  Bash 1 min, Ring of Frost 3 min, Holy Word: Chastise 30 s, Stampeding Roar and Spirit Walk 2 min); MoP values
  otherwise. Glyph-derived feats drop "Glyph of" (Enraged Speed, Burden of Guilt, Trembling Fear, Cowering Scream,
  Momentum). Icons and visuals are stock 3.3.5a.
- **Balance follows MoP, with documented exceptions.** Where a feat is not a straight copy of MoP, the
  [Balance](#balance) section says what differs and why.
- **Crowd control uses the stock diminishing-returns categories:** Holy Word: Chastise with Gouge/Repentance
  (disorient), Ring of Frost with Freezing Trap, Frostjaw with silences, Mass Entanglement and the other roots with
  roots, Cowering Scream and Trembling Fear with fears. Frostjaw lasts half as long against players (MoP).

## Balance

Feats use Blizzard's own MoP designs and MoP tuning, with crowd control on the stock diminishing-returns categories
and Blizzard's "against players" durations where MoP had them. One pick per row keeps any class from taking every
tool.

The guiding rules:

- **No feat adds damage for a damage spec, healing for a healer or damage mitigation/Survivability for a tank.**
- **If MoP gave something to every spec, so do we** (unless it breaks the rule above).
- **In raids, a feat may make a mistake recoverable, not the fight easier:** small, infrequent saves for one person
  (Cheat Death, Purgatory, Angelic Bulwark), nothing that changes how an encounter plays.

## PvP

AI was used to similate fights and check for balance, but in realitiy it will affect PvP balance. In general PvP should
play very closely to MoP.

### Where feats differ from MoP, and why

**Rules that apply to several feats**

- **Moved WotLK talents keep their 3.3.5 effect,** not MoP's version of the same talent: they are WotLK talents,
  and players know how they play. The exceptions are Shadowstep and Frozen Power, which are MoP's versions (below).
- **Abilities Cataclysm already had keep their Cataclysm cooldown:** Heroic Leap 1 min (MoP 45 s), Skull Bash 1 min
  (MoP 15 s), Ring of Frost 3 min (MoP 30 s), Holy Word: Chastise 30 s, Stampeding Roar and Spirit Walk 2 min. MoP's
  shorter cooldowns were tuned for MoP's pruned kits; WotLK kits are full, closer to Cataclysm's.
- **Where Blizzard later nerfed a MoP design, the nerf is used:** Dominate Mind does not work on players and has a
  1.8 s cast (10.0 / 5.2), Mighty Bash stuns for 4 s on a 1 min cooldown (9.0), Burst of Speed has a 3 s cooldown and
  removes snares only (6.1 / 5.2).
- **No movement speed above WotLK's:** speed feats use the "highest wins" aura or cap with the existing effects, so
  no class moves faster than it could in 3.3.5a. MoP stacked them.
- **Damage and throughput removed from utility abilities:** Heroic Leap deals no damage on landing, Holy Word: Chastise
  deals no damage (Cataclysm's did), Shadowstep has no damage buff on the next ability, Frozen Power has no damage bonus
  on frozen targets.
- **Mana costs are MoP's percentages of base mana,** which are cheap next to 3.3.5 costs.

**Individual feats**

| Feat | Here | MoP | Why |
|---|---|---|---|
| Evil is a Point of View | Replaces Turn Evil: works on any enemy, including players, with a 15 s cooldown | The same (MoP's Turn Evil has 15 s) | Not a deviation; listed because WotLK's own Turn Evil, which paladins without the feat keep, has no cooldown and works only on undead and demons |
| Relentless Charge | Charge cooldown −5 s; Charge generates 50 % less rage | Juggernaut: −8 s, no cost | Rage is a warrior's damage resource, so the feat costs some of it |
| Clemency | Hand of Freedom and Hand of Salvation have 2 charges; FeatsUI shows the count and the time to the next charge on the action buttons | Every Hand spell gets 2 charges | 3.3.5a has no spell charges, so the server emulates them on the cooldown (same sustained uptime as without the feat, two in a row when needed). Only the two Hands every spec uses, so it is not a Holy-only pick. Charges refill on relog |
| Death's Advance | The active speed burst only | Also a passive speed bonus | The passive duplicates Improved Unholy Presence |
| Purgatory | No effect in Frost Presence | Every spec | Frost Presence is WotLK's tank presence; a tank that cannot die for 3 s is tank throughput |
| Burst of Speed | 50 energy, on the global cooldown, 3 s cooldown | 50 energy, no cooldown (3 s came in 6.1) | With Sprint's off-GCD template and WoD's 30 energy it could run permanently; with both limits it cannot |
| Mass Entanglement | Spreads from the target to the 4 nearest enemies within 15 yd, at most 1 of them a player | Spreads to nearby enemies; no cap from 5.4 | MoP's radius is not in its data, so 15 yd is Legion's; the 5-target cap is MoP 5.0-5.3's. Without the player limit it rooted a whole 2v2 or 3v3 team for 20 s |
| Greater Invisibility | Removes up to 2 damage-over-time effects | The same, plus 90 % less damage taken while invisible and for 3 s after | Left out: with Alter Time, Ice Block and Ice Barrier, it would prevent more than a mage's health bar against a melee team |
| Alter Time | Returns position and health | Also mana, buffs and debuffs | Restoring mana and buffs is throughput |
| Conversion | While active, runic power comes only from abilities that spend runes: none from talents, Anti-Magic Shell, regeneration, Horn of Winter or Empower Rune Weapon | "Only base runic power generation while active" | The same rule, mapped onto WotLK's runic power sources (Chill of the Grave, Dirge, Butchery, Scent of Blood, Anti-Magic Shell, Horn of Winter, Empower Rune Weapon) |
| Cheat Death | 90 s internal cooldown, every spec; the 3.3.5 after-effect (up to 90 % less damage, scaled by resilience) | 90 s; 85 % less damage, not scaled | 90 s is MoP's; the rest is the moved WotLK talent |
| Deadened Nerves | −6 % damage taken, and a further −6 % from creatures | Not in MoP | Nobody took it at −6 %; the extra applies only against creatures, so it is the levelling and solo pick without changing PvP |
| Ring of Frost | 3 min cooldown; the freeze lasts 8 s on players, 10 s on creatures | 30 s cooldown, 10 s freeze | Cataclysm had it: its cooldown and its 8 s against players (4.0.6) |
| Frostjaw | Its root counts towards the silence diminishing returns | Silence and root on their own | The 3.3.5a core gives a spell one diminishing-returns group |
| Enraged Speed | +20 % speed for 4 s per Enrage, at most every 20 s | Glyph: speed while enraged | Our values; the glyph's are not in MoP's data |

PvP has not been tested against real players. Feats that spread a strong tool to every spec of a class and are worth
watching: Anti-Magic Zone (every DK), Mighty Bash (Restoration druids), Frozen Power (Frost Shock roots, every shaman),
Burst of Speed, Trap Launcher, Windwalk Totem, Ring of Frost (a 10 s AoE freeze for every mage), Holy Word: Chastise
and Skull Bash (an interrupt for every druid), Unending Resolve and Purgatory (survival cooldowns), Heroic Leap. Values are data (`mod_feats_tuning`, the spell rows in `data/`), so a
realm can retune or swap a feat without code changes. Issues and pull requests with PvP experience are welcome.

## Requirements

- AzerothCore 3.3.5a (master; uses the `OnPlayerCanLearnTalent`, `OnPlayerTalentsReset` and spec-swap player hooks).
- Clients: an unmodified 3.3.5a (build 12340) client plus this module's client files (below).
- Optional: mod-playerbots (bot feats), mod-individual-progression (`Feats.UseProgression`), ElvUI (skin addon).

## Installation

The server and every player's client must use the **same version** of mod-feats. The client patch carries the feat
spells and the trimmed talent trees, and the server expects exactly those. Every commit of this repository has a
matching server half (`src/`, `data/sql/`, `server/`) and client half (`client/`), so take both from the same commit or release.

Repository layout:

| Path | What it is | Who needs it |
|---|---|---|
| `src/`, `conf/`, `data/sql/` | the module: C++ code, config template, database SQL | the server |
| `server/` | optional: `dbc/Spell.dbc`, the server-side copy of the patch's `Spell.dbc` | servers that deploy DBC files |
| `client/` | ready-to-copy client files (`Data/patch-F.MPQ`, `Interface/AddOns/ElvUI_Feats/`) | every player |
| `addons/` | source of the optional ElvUI_Feats skin (FeatsUI itself ships only inside `patch-F.MPQ`) | addon developers |
| `docs/` | the talent calculator (see [Talent calculator](#talent-calculator)) | anyone |

### Server

1. **Back up your databases**, at least `acore_world` and `acore_characters`. Installing removes the moved talents
   from the trees (step 5), and uninstalling is manual for now (see [Uninstalling](#uninstalling)).
2. **Get the module** into your AzerothCore source tree:

   ```sh
   cd <azerothcore>/modules
   git clone https://github.com/UndeadRogue/mod-feats.git mod-feats
   ```

3. **Rebuild.** Re-run CMake so it picks up the new module, then build and install as usual. With `acore.sh`, run
   `./acore.sh compiler build`. With Docker, rebuild the images (`docker compose build`) and restart the stack. No
   core patch is needed: the module uses stock AzerothCore player hooks.
4. **Configure.** The install step puts `mod_feats.conf.dist` in the `modules/` folder of your config directory (for
   example `<install>/etc/modules/`, or `env/dist/etc/modules/` with Docker). Copy it to `mod_feats.conf` in the
   same folder. The defaults work; the options are listed under [Configuration](#configuration-mod_featsconf).
5. **Start the world server.** The database updater applies the module's SQL from `data/sql/` automatically, as long
   as `Updates.EnableDatabases` in `worldserver.conf` includes world and characters (the default, `7`, does). The
   SQL:
   - creates the `mod_feats_*` tables (world and characters) and fills the world ones;
   - adds the feat spells to `spell_dbc` (the server needs no modified DBC files, see the note below);
   - removes the talents that became feats from the talent trees (`talent_dbc`).

   A successful start logs a line like
   `feats: 3 rows, 90 feats, ... feat spells, ... exclusions (38 talents removed)`.
6. **Existing characters** who had points in a moved talent get those points refunded at their next login and can
   spend them again in the trees. Feat rows unlock at levels 40, 60 and 80 (55 for death knights).

**Spell.dbc on the server (optional).** The SQL is enough: `spell_dbc` adds the feat spells on top of the stock
`Spell.dbc`. If you would rather run the server on the same `Spell.dbc` the clients get (for example because your tools
read the DBC files, or you keep the server's DBC folder in sync with your client patch), copy `server/dbc/Spell.dbc`
into the `dbc/` folder of the server's `DataDir`, replacing the stock file, and restart. It is exactly the `Spell.dbc`
inside `client/Data/patch-F.MPQ`, so there is nothing to extract from the MPQ. If another module or patch already
replaces `Spell.dbc`, merge them as described under *Other custom patches* below.

Optional modules work automatically when they are installed. With **mod-playerbots**, bots pick their own feats
(`Feats.Bots.Enable`). With **mod-individual-progression**, a row can also require a progression state
(`Feats.UseProgression`).

**Upgrading:** `git pull` in `modules/mod-feats`, rebuild and restart (the updater applies the changed SQL), then give
players the new `client/` files (and copy `server/dbc/Spell.dbc` again if you deploy it).

### Client

Each player needs the contents of this repository's `client/` folder, from the same version as the server:

```
client/Data/patch-F.MPQ                the feat spells, the trimmed talent trees and the FeatsUI addon (the Feats tab)
client/Interface/AddOns/ElvUI_Feats/   optional: ElvUI skin for the Feats tab
```

Server owners can hand players that folder as it is (zip it up, or link to it on GitHub). The folder mirrors the
game's own layout, so copying the contents of `client/` into the game folder puts every file in the right place.

1. **Close the game.**
2. Copy `Data/patch-F.MPQ` into the `Data/` folder of your 3.3.5a (build 12340) client, next to `common.MPQ` and
   `patch.MPQ`. Do **not** also install a loose `Interface/AddOns/FeatsUI` folder: FeatsUI is already inside the
   patch, and a second copy conflicts with it.
3. Optional, **ElvUI users only:** copy `Interface/AddOns/ElvUI_Feats` into your client's `Interface/AddOns/`. It
   needs ElvUI and skins the Feats tab to match.
4. Start the game. At character select, the **AddOns** list shows **FeatsUI** (and **ElvUI_Feats** if you installed
   it); make sure they are enabled. In game, open the talent frame (`N`). A **Feats** tab sits next to Talents and
   Glyphs.

**Other custom patches.** The game loads the `patch-?.MPQ` files in order, and when two patches contain the same
file, the later one wins **completely**. `patch-F.MPQ` contains its own `Spell.dbc`, `SkillLineAbility.dbc` and
`Talent.dbc`. If your server already ships another patch that replaces one of these (other custom spells or
talents), whichever loads later hides the other's changes, and either the feats or the other content breaks. Merge
them into one patch instead. `patch-F.MPQ`'s tables are the stock 3.3.5a tables plus the feat spells and
SkillLineAbility rows, minus the moved talents, so comparing them with the stock tables in a DBC editor gives the
rows to add to (or remove from) your own copies.

**Uninstalling (client):** delete `Data/patch-F.MPQ` and `Interface/AddOns/ElvUI_Feats`.

#### Troubleshooting

- **No Feats tab:** check that `patch-F.MPQ` is in `Data/` (not `Data/enUS/`) and that FeatsUI is enabled in the
  AddOns list. Delete any loose `Interface/AddOns/FeatsUI` folder.
- **Feats show as unknown spells, or the moved talents are still in the trees:** another patch replaces `Spell.dbc`
  or `Talent.dbc` after this one (see *Other custom patches*), or the client files are from a different release
  than the server.

## Configuration (`mod_feats.conf`)

| Option | Default | |
|---|---|---|
| `Feats.Enable` | 1 | Module on/off |
| `Feats.ResetWithTalents` | 1 | A paid talent reset at a trainer also clears the active spec's feats |
| `Feats.FreeRespec` | 0 | Let players clear a row at any time (testing) |
| `Feats.UseProgression` | 0 | Honour a row's `required_progression` (mod-individual-progression) |
| `Feats.GateCheckInterval` | 5000 | ms between checks for level changes that fire no hook |
| `Feats.Announce` | 1 | Login message about unlocked rows |
| `Feats.Bots.Enable` | 1 | Bots fill their rows from `mod_feats_bot_template` |
| `Feats.DatabaseInfo` | "" | Own characters DB connection; empty = the core's |

Rows, row levels (per class), feats, the spells they teach and bot preferences are tables in the world DB
(`mod_feats_*`); see `data/sql`.

## How players use it

- Open the talent frame, **Feats** tab. Pick one feat per unlocked row; picking an empty row is free.
- With dual specialization, selecting the other spec in the talent frame previews its feats, as it previews its
  talents; activate that spec to change them.
- No talent is ever locked: a talent that became a feat is simply gone from its tree (the client patch removes it).
- A paid talent reset at a trainer clears the active spec's picks (`Feats.ResetWithTalents`).
- GM commands: `.feat list | learn <feat> | unlearn <row> | reset [spec] | reload`.

## Uninstalling

Remove the module and rebuild. There is no uninstall SQL yet. The module removes the moved talents by adding override
rows to the world table `talent_dbc` (empty in stock AzerothCore), so deleting the rows it added restores the trees:
the IDs are in the `DELETE FROM talent_dbc` line of `data/sql/db-world/base/02_feats_data.sql`, or restore the table
from your backup. The `mod_feats_*` tables can then be dropped.
Characters keep the refunded points and can spend them in the restored talents. If you deployed
`server/dbc/Spell.dbc`, put the stock `Spell.dbc` back in the server's `dbc/` folder. Players delete `Data/patch-F.MPQ` and
`Interface/AddOns/ElvUI_Feats`.

## Talent calculator

Try it online: **https://undeadrogue.github.io/mod-feats/calculator/**

It shows each class's feat rows (your normal talent trees are unchanged and not part of the calculator), with
tooltips, a level slider for row unlocks, and a shareable link to your picks. The source is `docs/calculator/`, a
static page: open `docs/calculator/index.html` in a browser, or serve `docs/` with GitHub Pages.

## Credits

- The row system is Blizzard's Mists of Pandaria talent design; feat values come from Blizzard's MoP Classic and
  retail game data and patch notes.
- Module code, SQL and addons: this project. No code is mirrored from another core.
