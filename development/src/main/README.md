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
   Fit target. If the zones are full, try working the gaps between blows.
5. Reheat the piece and lower it into the bath opposite the coals. Hold
   it fully submerged for 0.8 seconds. In VR lower the tongs a little more
   if the dip prompt persists. Lift the blade with the tongs to inspect
   its taper. On desktop the tongs bring it back to the anvil automatically.

## Brew a potion

The station supplies the water. Follow the amber ring. In VR tilt the mouth
of the container over the opening. On desktop aim with the mouse and hold
Attack to tip a container or lower the ladle. Tools change automatically.

1. Fill the pot with water. A stream outside the rim won't count.
2. Make four separate cuts at the marked flowers. Lift the knife between cuts.
   On desktop tap Attack for each stroke.
3. Tilt the cup of cut petals into the cauldron.
4. Pound the wheat in the mortar four times. Tip the ground wheat into the pot.
5. Stir just below the surface in two full circles in one direction. On
   desktop hold Attack and trace the circles with the mouse. Keep away from
   the centre and rim. Wait for at least 50% heat. Prolonged boiling
   lowers the quality.
6. Dip the ladle upright into the liquid. On desktop release Attack after filling.
   Pour into the left filter for Restore Health or the right still for Fortify
   Health. Finish pouring into the same receiver.
7. Wait two seconds to strain or 5.5 seconds to distil. Quality of 80 or more
   gives a second-tier potion.

## Collect the result

Release both triggers. Hold the tool trigger or Attack for **one second** to
make an item. Hold the other trigger or Block to finish practice without
spending ingredients. If materials are missing you can leave and return later.

| Item | Cost on confirmation |
| --- | --- |
| Iron dagger | One iron ingot and one leather strip |
| Iron sword | Two iron ingots and one leather strip |
| Either potion | One blue mountain flower and one wheat |

Results are standard Skyrim items. Each station saves progress in the SKSE
co-save alongside the game save. Keep the pair together. Re-enter after loading.

## Configuration

Edit `SKSE/Plugins/TIC.ini`, then restart the game. `Russian=1` in
`[Interface]` requires a Cyrillic font. `LeftHanded=1` in `[VR]` puts
the hammer and utensils in the left hand and swaps the fire and bath.
`HeightBelowEyes` increases as you lower the table. Adjust `Distance` for reach
or `PitchDegrees` for controller angle. Use `Haptics=0` to disable feedback.
If another mod uses both grips, set `Gestures=0` and use F7 or F8 instead.
