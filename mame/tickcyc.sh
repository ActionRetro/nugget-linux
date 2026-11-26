#!/bin/bash
# Cycles from the level-1 (VIA) interrupt entry to the rte that ends it, logged
# by MAME's debugger to error.log as "C<cycles>". Idle shell unless commands given.
IH=$(awk '$3=="inthandler1"{print $1}' System.map-mame)
# the rte at the end of each RESTORE_ALL (offsets checked with objdump)
R1=$(printf %x $((0x$(awk '$3=="Lkernel_return"{print $1}' System.map-mame) + 10)))
R2=$(printf %x $((0x$(awk '$3=="Luser_return"{print $1}' System.map-mame) + 30)))
cat > tick.dbg <<DBG
bpset $IH,1,{temp0=totalcycles; temp1=1; g}
bpset $R1,temp1,{logerror "C%d\n",totalcycles-temp0; temp1=0; g}
bpset $R2,temp1,{logerror "C%d\n",totalcycles-temp0; temp1=0; g}
g
DBG
rm -f error.log
(python3 serial-bridge.py --log serial.log --idle 300 --char-delay 0.005 "$@" > bridge.out 2>&1 &)
sleep 2
MACPLUS_DBG_SCRIPT=tick.dbg SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin mame macplus -debug -debugger none -log -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M -modem null_modem -bitb1 socket.127.0.0.1:6502 -video none -sound none -nothrottle -seconds_to_run ${SECS:-130} -autoboot_script dbg.lua > mame.out 2>&1
pkill -f serial-bridge.py
grep "^C" error.log | tail -${LAST:-1000} | sed 's/^C//' | sort -n | awk '{a[NR]=$1; s+=$1} END{printf "n=%d mean=%d median=%d p90=%d max=%d cycles; mean = %.2f ms at 7.8336 MHz (real Plus)\n", NR, s/NR, a[int(NR/2)], a[int(NR*0.9)], a[NR], s/NR/7833.6}'
