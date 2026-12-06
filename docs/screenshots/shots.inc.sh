click 278 85; sleep 1
click 212 134; shot 10-add-menu 2
xdotool key Down Return; shot 11-one-effect 3
click 212 134; sleep 1
for i in $(seq 1 12); do xdotool key Down; done; xdotool key Return; shot 12-two-effects 3
click 212 134; sleep 1
for i in $(seq 1 15); do xdotool key Down; done; xdotool key Return; shot 13-three-effects 3
