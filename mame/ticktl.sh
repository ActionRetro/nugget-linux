#!/bin/bash
# Cycle timeline of idle timer ticks: cycles since level-1 interrupt entry at
# the first entry of each listed function, logged by MAME's debugger.
FUNCS="${FUNCS:-legacy_timer_tick update_process_times sched_tick update_wall_time irq_exit __irq_exit_rcu handle_softirqs run_timer_softirq rcu_core}"
{
echo 'bpset 5620,1,{temp0=totalcycles; temp1=1; g}'
for f in $FUNCS; do
  a=$(awk -v f=$f '$3==f{print $1}' System.map-mame | head -1)
  [ -n "$a" ] && echo "bpset $a,temp1,{logerror \"$f %d\\n\",totalcycles-temp0; g}"
done
echo 'bpset 55da,temp1,{temp1=0; logerror "END %d\n",totalcycles-temp0; g}'
echo 'bpset 55fa,temp1,{temp1=0; logerror "END %d\n",totalcycles-temp0; g}'
echo g
} > tl.dbg
rm -f error.log
MACPLUS_DBG_SCRIPT=tl.dbg SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy MACPLUS_IMAGE=../image.bin mame macplus -debug -debugger none -log -window -nomaximize -rompath roms -cfg_directory "$(mktemp -d)" -kbd "" -ramsize 4M -video none -sound none -nothrottle -seconds_to_run ${SECS:-90} -autoboot_script dbg.lua > mame.out 2>&1
grep -E "^[a-zA-Z_]+ [0-9]+$" error.log | tail -${LAST:-40}
