drag() { xdotool mousemove "$1" "$2"; sleep 0.3; xdotool mousedown 1; sleep 0.3; xdotool mousemove_relative 5 5; sleep 0.3; xdotool mousemove "$3" "$4"; sleep 0.5; xdotool mouseup 1; }
click 278 85; sleep 1
click 212 134; shot 50-add-menu 2
click 200 223; sleep 2   # Delay
click 212 134; sleep 1; click 200 385; sleep 2   # Reverb
click 212 134; sleep 1; click 200 574; sleep 2   # Resonator
shot 51-effects-rack 2
click 639 449; shot 52-resonator-settings 3
click 639 449; sleep 1
drag 966 391 862 141; sleep 1
click 389 85; shot 53-matrix 3
click 278 85; sleep 1
click 212 134; sleep 1; click 200 601; sleep 3; shot 54-with-ultracomb 3
