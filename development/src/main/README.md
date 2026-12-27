# TIC | Forge and apothecary

[Русский](README.ru.md)

Install the alpha ZIP in its own MO2 profile. Skyrim VR 1.4.15.0 and
Skyrim SE 1.7.104.0 each need their corresponding SKSE and Address Library.
Install the Microsoft Visual C++ x64 runtime. Disable other copies of TIC.
Keep SKSE, meshes and textures at the mod root, with the NIF and DDS files loose.
No ESP is required.

## Open a station

Choose a clear, level area out of combat. In VR sheathe your weapons, face forward
and make room for short hand movements. Keep your hands away from walls, furniture
and other people. Never lean on a virtual table or swing into a real surface.

| Action | VR controllers | Keyboard |
| --- | --- | --- |
| Forge | Hold both grips with the left hand higher | F8 |
| Brew | Hold both grips with the right hand higher | F7 |
| Leave and keep work | Repeat either gesture | F7 or F8 |

Separate your hands vertically by about 25–30 cm. Hold for 1.2 seconds with
both triggers released. After the short vibration, release both grips before
the five-second timeout. The station appears after release. Look down at it.
Skyrim can also bind grips to sneak, jump or shout. Use F7/F8 with
`Gestures=0` if those controls interfere.
The table stays in place as you turn your head. Exit and re-enter to move it.
Loss of tracking interrupts the current motion. A longer interruption closes the station.

To **discard unfinished work** at the current station, hold both triggers
(both attacks on desktop) for two seconds. Release early to cancel.

## Forge a blade

1. Use the tongs to move the billet over the coals. On desktop use movement
   keys or the left stick. Keep it level for about five seconds. Aim for 75%
   heat. A cold blow damages the metal. Overheating also reduces quality.
2. Return the billet to the anvil. Raise the hammer and tap with the face of
   the head. A short downward motion is enough. On desktop aim with the
   centre of the view and press Attack. Hold Block to inspect.
3. Work the near, middle and tip sections. Space the blows along the length
   and keep a steady rhythm for a bonus. Reheat below 45%. Use the tongs
   trigger or Block + Jump to flip the stock. On desktop Jump alone rotates it.
4. The hammer trigger or Activate selects an iron dagger or sword before
   quenching. Previous work counts. Cover both faces and meet the displayed
   Fit target. If all six zones are full but Fit is low, strike between
   the blue marks. Slide the marked section over the anvil first.
   A deep dent cannot be repaired by hitting it again.
5. Reheat the piece and lower it into the bath opposite the coals. Hold
   it fully submerged for 0.8 seconds. In VR lower the tongs a little more
   if the dip prompt persists. Lift the blade with the tongs to inspect
   its taper. On desktop the tongs bring it back to the anvil automatically.

## Brew a potion

Choose the recipe before pouring. On desktop press Activate (normally E).
In VR keep the jug upright and tap the trigger of the hand holding it.
Each press cycles through water, wine and Nord mead. The first drop locks
the recipe. To change it, discard the batch and open the station again.
At the empty pot and on the finished item, the HUD lists any missing
materials. You can still practise the whole recipe without them.

| Base | Cut on the board | Crush in the mortar | Attribute |
| --- | --- | --- | --- |
| Water, supplied | Blue mountain flower | Wheat | Health |
| Wine, one raised band | Red mountain flower | Briar heart | Magicka |
| Nord mead, two raised bands | Torchbug thorax | Large antlers | Stamina |

Follow the amber ring. In VR tilt the spout over the opening. On desktop aim
with the mouse and hold Attack to tip a container or lower the ladle.
Tools change automatically.

1. Fill the pot with the selected base. A stream outside the rim won't count.
2. Make four separate cuts at the four marks on the board. Lift the knife between cuts.
   On desktop tap Attack for each stroke.
3. Tip the chopped ingredient into the cauldron.
4. Pound the second ingredient four times. Tip the powder into the pot.
5. Stir just below the surface in two full circles in one direction. On
   desktop hold Attack and trace the circles with the mouse. Keep away from
   the centre and rim. Wait for at least 50% heat. Prolonged boiling
   lowers the quality.
6. Dip the ladle upright into the liquid. On desktop release Attack after filling.
   Use the left filter to restore the chosen attribute or the right still to
   fortify it. Finish pouring into the same receiver.
7. Wait two seconds to strain or 5.5 seconds to distil. Quality of 80 or more
   gives a second-tier potion. Watch the cup fill below the funnel. The
   copper coil takes a second to begin dripping. The sealed bottle appears
   at the front of the bench on the chosen side.

## Collect the result

Release both triggers first. Hold your choice for **one second**. The HUD
shows the action and progress. Release early to keep the work on the bench.

| Input | Take the result | Discard it without spending materials |
| --- | --- | --- |
| Desktop | Attack | Block |
| VR, right-handed tools | Right trigger | Left trigger |
| VR, left-handed tools | Left trigger | Right trigger |

The same hand takes the blade and the potion, even when the hammer is hidden
and you can only see the tongs. If you lack materials, leave the station and
return later.

| Item | Cost on confirmation |
| --- | --- |
| Iron dagger | One iron ingot and one leather strip |
| Iron sword | Two iron ingots and one leather strip |
| Potion | One of each listed ingredient, plus the wine or mead if used |

Both ordinary Wine records work. Alto Wine and other meads are separate
items. If any item is missing, the full bottle and ingredients are retained.
TIC reads 0.2.0 batches as water recipes. Keep a paired save from before
the upgrade if you plan to return to 0.2.0.

Results are standard Skyrim items. Each station saves progress in the SKSE
co-save alongside the game save. Keep the pair together. Re-enter after loading.

## Configuration

Edit `SKSE/Plugins/TIC.ini`, then restart the game. `Russian=1` in
`[Interface]` requires a Cyrillic font. `LeftHanded=1` in `[VR]` puts
the hammer and utensils in the left hand and swaps the fire and bath.
`HeightBelowEyes` increases as you lower the table. Adjust `Distance` for reach
or `PitchDegrees` for controller angle. Use `Haptics=0` to disable feedback.
With VRIK build 80700 or newer, TIC temporarily curls the fingers holding a
visible tool. Set `ToolGrip=0` to leave hand poses to another mod. TIC skips
finger changes automatically when HIGGS or BodySlots is loaded. VRIK is optional.
If another mod uses both grips, set `Gestures=0` and use F7 or F8 instead.
