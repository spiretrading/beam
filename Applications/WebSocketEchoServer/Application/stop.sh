#!/bin/bash
APPLICATION="WebSocketEchoServer"
PID_FILE="pid.lock"
LOCK_FILE=".instance.lock"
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

if [[ ! -f "$PID_FILE" ]]; then
  wait_for_release
  exit
fi
pid=$(<"$PID_FILE")
status=0
./check.sh -p "$pid" > /dev/null || status=$?
if((status == 1)); then
  wait_for_release
  exit
elif((status != 0)); then
  exit "$status"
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
