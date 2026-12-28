#!/bin/bash
APPLICATION="WebSocketEchoServer"
PID_FILE="pid.lock"
LOCK_FILE=".instance.lock"
dry_run=false
for argument in "$@"; do
  if [[ "$argument" == "--dry-run" ]]; then
    dry_run=true
  fi
done
if $dry_run; then
  echo "[DRY RUN] Stopping $APPLICATION"
fi
trap 'exit 1' HUP INT TERM

wait_for_termination() {
  local deadline=$((SECONDS + 300))
  local interval_tenths=1
  local max_interval_tenths=100
  local status
  while((SECONDS < deadline)); do
    status=0
    ./check.sh -p "$pid" > /dev/null || status=$?
    if((status == 1)); then
      return 0
    elif((status != 0)); then
      return 2
    fi
    sleep "$((interval_tenths / 10)).$((interval_tenths % 10))"
    interval_tenths=$((interval_tenths * 2))
    if((interval_tenths > max_interval_tenths)); then
      interval_tenths=$max_interval_tenths
    fi
  done
  return 1
}

wait_for_release() {
  if [[ ! -f "$LOCK_FILE" ]]; then
    return 0
  fi
  local lock_command
  if [[ "$(uname -s)" == "Linux" ]]; then
    lock_command=(flock -n)
  else
    lock_command=(lockf -s -t 0)
  fi
  if ! command -v "${lock_command[0]}" > /dev/null; then
    return 0
  fi
  if $dry_run; then
    echo "  Would wait up to 300 seconds if $LOCK_FILE is held"
    return 0
  fi
  local deadline=$((SECONDS + 300))
  while((SECONDS < deadline)); do
    if (exec 9>> "$LOCK_FILE" && "${lock_command[@]}" 9) 2> /dev/null; then
      return 0
    fi
    sleep 0.5
  done
  echo "Error: $APPLICATION has not released $LOCK_FILE." >&2
  return 1
}

status=1
pid=""
if [[ -f "$PID_FILE" ]]; then
  if ! pid=$(<"$PID_FILE") && $dry_run; then
    exit 2
  fi
  status=0
  BEAM_DRY_RUN=$dry_run ./check.sh -p "$pid" > /dev/null || status=$?
fi
if((status == 1)); then
  if $dry_run; then
    echo "  Status: Not running"
    if [[ -n "$pid" ]]; then
      echo "  No matching process for PID $pid"
    fi
    if [[ ! -f "$LOCK_FILE" ]]; then
      echo "No action required."
    fi
  fi
  wait_for_release
  exit
elif((status != 0)); then
  exit "$status"
fi
if $dry_run; then
  echo "  Status: Running (pid $pid)"
  echo "  Would send SIGTERM to process $pid"
  echo "  Would wait up to 300 seconds for termination"
  echo "  If still running after rechecking the process:"
  echo "    Would send SIGKILL to process $pid"
  echo "    Would wait up to 300 seconds for termination"
  echo "    Would record forced termination in the latest server log, if any"
  wait_for_release
  exit
fi
if ! kill -SIGTERM "$pid" 2> /dev/null; then
  echo "Error: Unable to signal $APPLICATION (pid $pid)." >&2
  exit 1
fi
status=0
wait_for_termination || status=$?
if((status == 2)); then
  exit 1
elif((status != 0)); then
  status=0
  ./check.sh -p "$pid" > /dev/null || status=$?
  if((status == 0)); then
    if ! kill -SIGKILL "$pid" 2> /dev/null || ! wait_for_termination; then
      echo "Error: Unable to terminate $APPLICATION (pid $pid)." >&2
      exit 1
    fi
    log_file=$(ls -t srv_*.log 2> /dev/null | head -n 1)
    if [[ -n "$log_file" ]]; then
      echo "Forcefully terminated $APPLICATION." >> "$log_file"
    fi
  elif((status != 1)); then
    exit "$status"
  fi
fi
wait_for_release
