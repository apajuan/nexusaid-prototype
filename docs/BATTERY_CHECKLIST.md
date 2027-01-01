# Battery checklist for the technician

This kit runs from one 18650 lithium cell. A technician, or a teacher who
knows lithium batteries, does this page. Students can watch. Use it with
`docs/wiring/wiring_diagram.pdf` (revision C5).

Do not use the blue cell printed "ICR 18650 2800mAh". It has no brand, so
nobody can check how it was made.

None of this has been tried on the real parts yet. Numbers marked (est) are
estimates to measure.

## 1. Check the cell before wiring

- [ ] It is new and has a brand and model. Example: Samsung INR18650-25R.
- [ ] It is rated 2000 mAh or more, and not more than about 3600 mAh.
- [ ] It has nickel tabs already welded on. Never solder onto the cell itself.
      If it has no tabs, use a one-slot 18650 holder.
- [ ] No dents, leaks, rust or torn wrap.
- [ ] It reads between 3.0 V and 4.2 V. If not, do not use or charge it.

Cover both tabs with tape until step 3.

## 2. Wire everything except the cell

- [ ] Blue board: read the small resistor R3. "122" means it charges at about
      1 A. If it says something else, look up the current. It must not be more
      than half the cell's mAh (1.25 A for a 2500 mAh cell).
- [ ] Black board: cover its USB-C port so that nothing can be plugged in.
- [ ] Wire this path with 22 AWG wire or thicker:
      fuse, blue board B+, blue board OUT+, INA219 VIN+, INA219 VIN-,
      black board battery +, black board 5V +, switch, USB-C lead 5 V wire.
- [ ] Ground starts at OUT- on the blue board. It goes to black board
      battery -, black board 5V -, INA219 GND and the USB-C lead's ground wire.
- [ ] Fuse: 3 A slow-blow (2 A to 4 A slow-blow also works). Leave the fuse
      out of its holder for now.
- [ ] Meter on beep mode: no beep between B+ and B-, OUT+ and OUT-, or 5 V and
      GND. A short beep that stops is fine.
- [ ] Meter on beep mode: no beep between B- and OUT-. If they beep, the
      protection is bypassed. Find the wire that joins them.

## 3. Connect the cell last

Switch off. Fuse out. USB-C lead not plugged into the hub.

- [ ] Keep one tab taped while working on the other.
- [ ] Cell minus tab to B- on the blue board. Nowhere else.
- [ ] Cell plus tab to the fuse holder, with the shortest wire you can.
- [ ] Solder only on the loose end of each tab, and quickly. Cover each joint.
- [ ] Check plus and minus once more with the meter. Then put the fuse in.
- [ ] OUT+ to OUT- shows about the same voltage as the cell. If it shows 0 V,
      plug a phone charger into the Micro-USB port for a few seconds. These
      boards often need that once.

## 4. Test the 5 V before the hub

- [ ] Switch on. The USB-C lead's 5 V wire reads 4.75 V to 5.25 V.
      If it reads 0 V, touch the K pad on the black board to its battery -
      for a moment. If that is always needed, fit a small push button there.
- [ ] Switch off, plug the lead into the hub port marked USB, switch on.
- [ ] The hub starts and stays on with the screen lit for 10 minutes.
- [ ] The hub stays on for 10 minutes with the screen off.
- [ ] Nothing in the battery part is too hot to touch.
- [ ] Current from the cell with the screen on: ______ mA (est 870).
      Stop if it is over 1500 mA.

## 5. First charge, with someone watching

- [ ] Switch the hub off.
- [ ] Put the kit on a hard floor or table, lid open, away from cloth and paper.
- [ ] Use a 5 V phone charger of 1 A or more, in the Micro-USB port only.
- [ ] The charger board gets hot (about 1.3 W, est). The cell must stay below
      45 C. If it gets hotter, swells, smells or hisses, unplug the charger,
      move people away and do not touch it.
- [ ] The light changes when it is full, after about 3 to 4 hours (est).
- [ ] The cell reads 4.15 V to 4.25 V when full. Above 4.25 V, stop using the
      board.

Checked by: ____________________   Date: ______________

## Rules for everyone using the kit

- Switch the hub off before charging. If it is on, the cell gets only about a
  sixth of the current and the charger never finishes.
- Alarms do not work while the hub is off. For a long test, or to keep the
  alarms on, unplug the lead from the hub's USB port and run the hub from a
  phone charger plugged into that port. The cell can then charge at the same
  time with the kit's switch off.
- Never charge through the black board's USB-C port.
- Never charge overnight or with nobody there.
- One charge lasts about 3 hours with the screen on, or 9 hours with it off
  (est). A 24 hour test needs a phone charger on the hub.
- Not using the kit for two weeks or more: take the fuse out.
