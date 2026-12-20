#!/bin/sh
# Runs INSIDE the vitasdk container (called by symbolize_log.sh): one pass over the log, everything in awk, so it does not depend on the host's shell.
#   sh tools/symbolize_inner.sh log.txt vita/build/ZumasRevengeVita [nm-substitute-file]
LOG=$1; ELF=$2
if [ -n "$3" ]; then REFELF=$(cat "$3"); else REFELF=$(arm-vita-eabi-nm "$ELF" | awk '$3=="zuma_mem_report"{print $1}'); fi
echo "zuma_mem_report in ELF: 0x$REFELF"
# allocation sites, summed over the WHOLE log (every [alloc] block), biggest total first
awk -v refelf="$REFELF" '
function hex(s,   i,c,v,d) { s = tolower(s); sub(/^0x/, "", s); v = 0; for (i = 1; i <= length(s); i++) { c = substr(s, i, 1); d = index("0123456789abcdef", c) - 1; if (d < 0) return -1; v = v * 16 + d } return v }
/^\[mem\] ref=0x[0-9a-fA-F]+$/ { ref = hex(substr($2, 5)); ref = ref - (ref % 2); if (ncur > 0) { delete LAST; for (k in CUR) { LAST[k] = CUR[k]; SNAP[nb + 1, k] = CUR[k]; SKEYS[nb + 1] = SKEYS[nb + 1] " " k } nb++; nlast = ncur } delete CUR; ncur = 0; next }
/^\[live\] 0x[0-9a-f]+ n=-?[0-9]+ kb=-?[0-9]+$/ {
  if (ref == 0) next
  a = hex($2); a = a - (a % 2); e = a - ref + hex(refelf); CUR[e] = substr($4, 4) + 0 " " substr($3, 3) + 0; ncur++; next }
/^\[alloc\] 0x[0-9a-f]+ n=[0-9]+ kb=[0-9]+$/ {
  if (ref == 0) next
  a = hex($2); a = a - (a % 2); e = a - ref + hex(refelf); N[e] += substr($3, 3) + 0; K[e] += substr($4, 4) + 0; next }
END { for (e in K) printf "%d %d %d\n", K[e], N[e], e
      if (ncur > 0) for (e in CUR) print "L", CUR[e], e > "/tmp/zuma_live.txt"; else for (e in LAST) print "L", LAST[e], e > "/tmp/zuma_live.txt"
      # growth over the last ~40 reports (~200 s of play): live kb at the last report minus live kb 40 reports earlier
      if (ncur > 0) { for (k in CUR) { SNAP[nb + 1, k] = CUR[k]; SKEYS[nb + 1] = SKEYS[nb + 1] " " k } nb++ }
      lastb = nb; baseb = nb - 40; if (baseb < 1) baseb = 1
      if (lastb > baseb) { m = split(SKEYS[lastb], KS, " ")
        for (i = 1; i <= m; i++) { k = KS[i]; split(SNAP[lastb, k], a2, " "); b0 = 0; n0 = 0; if ((baseb, k) in SNAP) { split(SNAP[baseb, k], b2, " "); b0 = b2[1]; n0 = b2[2] }
          if (a2[1] - b0 > 0) print "G", a2[1] - b0, a2[2] - n0, k, (lastb - baseb) > "/tmp/zuma_grow.txt" } } }' "$LOG" | sort -rn | head -${TOP:-40} > /tmp/zuma_sites.txt
echo "total kb  allocations  avg bytes  function  (file:line)   [summed over the whole log]"
while read kb n e; do
  h=$(printf '%x' "$e")
  if [ -n "$3" ]; then fn="(no addr2line in test)"; else fn=$(arm-vita-eabi-addr2line -e "$ELF" -f -C -i "$h" | paste -sd'|' -); fi
  awk -v kb="$kb" -v n="$n" -v h="$h" -v fn="$fn" 'BEGIN { printf "%9d %11d %8.1f  0x%s  %s\n", kb, n, (n ? kb * 1024 / n : 0), h, fn }'
done < /tmp/zuma_sites.txt

rm -f /tmp/zuma_grow.txt.sorted
# memory that was STILL allocated at the last report (allocations minus frees) = the leaks
if [ -s /tmp/zuma_live.txt ]; then
  echo
  echo "STILL ALLOCATED at the last [live] report (the real leaks):  kb  live-objects  avg-bytes  function"
  sort -k2 -rn /tmp/zuma_live.txt | head -${TOP:-40} | while read tag kb n e; do
    h=$(printf '%x' "$e")
    if [ -n "$3" ]; then fn="(no addr2line in test)"; else fn=$(arm-vita-eabi-addr2line -e "$ELF" -f -C -i "$h" | paste -sd'|' -); fi
    awk -v kb="$kb" -v n="$n" -v h="$h" -v fn="$fn" 'BEGIN { printf "%9d %11d %8.1f  0x%s  %s\n", kb, n, (n ? kb * 1024 / n : 0), h, fn }'
  done
fi

# growth over the last ~40 reports (about 200 s): which sites kept growing = what is eating the heap right now (e.g. while sitting on a screen)
if [ -s /tmp/zuma_grow.txt ]; then
  echo
  echo "GROWING over the last ~40 reports (kb gained, objects gained, function):"
  sort -k2 -rn /tmp/zuma_grow.txt | head -${TOP:-25} | while read tag kb n e span; do
    h=$(printf '%x' "$e")
    if [ -n "$3" ]; then fn="(no addr2line in test)"; else fn=$(arm-vita-eabi-addr2line -e "$ELF" -f -C -i "$h" | paste -sd'|' -); fi
    awk -v kb="$kb" -v n="$n" -v h="$h" -v fn="$fn" 'BEGIN { printf "%9d %11d  0x%s  %s\n", kb, n, h, fn }'
  done
fi
