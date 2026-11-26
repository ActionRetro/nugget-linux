#!/bin/bash
# Instruction-trace N timer interrupts (from the 300th at an idle shell) to tick.tr,
# then total the instructions by kernel function.
N=${N:-5}
cat > tt.dbg <<DBG
bpset 5620,1,{temp1=1; g}
bpset 5622,temp2>=#${AT:-4000}&&temp2<#$((${AT:-4000}+N)),{trace tick.tr,maincpu,noloop; g}
bpset 55da,temp1,{temp1=0; temp2=temp2+1; trace off; g}
bpset 55fa,temp1,{temp1=0; temp2=temp2+1; trace off; g}
g
DBG
rm -f tick.tr
(python3 serial-bridge.py --log serial.log --idle 300 --char-delay 0.005 'echo hi' > bridge.out 2>&1 &)
sleep 2
MACPLUS_DBG_SCRIPT=tt.dbg SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin mame macplus -debug -debugger none -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle -seconds_to_run ${SECS:-120} -autoboot_script dbg.lua > mame.out 2>&1
pkill -f serial-bridge.py
