#!/usr/bin/env python3
"""Run one finite, exact-PID game FG request and preserve bounded evidence.

An optional short SIGSTOP/SIGCONT interval tests an actual source-time hitch.
That interval is recorded as an external test action, never inferred to be a
natural performance event. This tool does not enter scenes or accept quality.
"""
import argparse
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
APP = Path.home() / 'Library/Containers/io.playcover.PlayCover/Applications/com.gryphline.endfield.ios.app'
CONTAINER = Path.home() / 'Library/Containers/com.gryphline.endfield.ios/Data/tmp'


def read_json(path):
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError):
        return None


def process(pid):
    p = subprocess.run(['ps', '-p', str(pid), '-o', 'lstart=', '-o', 'command='],
                       text=True, capture_output=True, check=False)
    line = p.stdout.strip()
    if p.returncode or not line.endswith(' ' + str(APP / 'Endfield')):
        raise RuntimeError('Expected Endfield PID is absent or changed')
    return line


def save_json(path, value):
    tmp = path.with_name(path.name + '.writing')
    tmp.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n')
    os.replace(tmp, path)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--pid', required=True, type=int)
    ap.add_argument('--tag', required=True)
    ap.add_argument('--frames', type=int, default=120)
    ap.add_argument('--seconds', type=float, default=8)
    ap.add_argument('--checks', action='store_true')
    ap.add_argument('--capture', action='store_true')
    ap.add_argument('--presentation-mode', choices=('offscreen-queue', 'completion-queue', 'same-cb'),
                    default='offscreen-queue')
    ap.add_argument('--readiness-lead-source-intervals', type=int, choices=(1, 2), default=2,
                    help='Number of source intervals used to arm frame interpolation (1 or 2)')
    ap.add_argument('--output-dir', required=True, type=Path)
    ap.add_argument('--build-manifest', type=Path, default=ROOT / 'build-manifest.json',
                    help='Manifest for the dylib deployed to the game')
    ap.add_argument('--gap-ms', type=float, default=0)
    ap.add_argument('--gap-after-selected', type=int, default=20)
    args = ap.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9-]{1,24}', args.tag):
        ap.error('Use 1 to 24 ASCII letters, digits or hyphens for --tag')
    if not 4 <= args.frames <= 1800 or not 1 <= args.seconds <= 30:
        ap.error('Production finite limit: 4..1800 sources, [1,30] seconds')
    if args.gap_ms and not 55 <= args.gap_ms <= 200:
        ap.error('Controlled process pause must be 55..200 ms')
    if args.gap_ms and not 1 <= args.gap_after_selected < args.frames - 4:
        ap.error('Leave sources for post-gap Seed, Warmups and Candidate')
    identity = process(args.pid)
    out = args.output_dir.resolve()
    out.mkdir(parents=True, exist_ok=True)
    stem = f'{args.tag}-{args.pid}'
    live = CONTAINER / f'ufr-game-fg-{args.tag}-{args.pid}.json'
    request_path = CONTAINER / 'ufr-game-fg.request.json'
    if live.exists() or (out / f'{stem}-run.json').exists():
        raise RuntimeError('Unique tag required; refusing to overwrite evidence')
    if request_path.exists():
        raise RuntimeError('Another request file exists; inspect before replacing')
    latest = read_json(CONTAINER / 'ufr-game-fg.status.json') or {}
    if latest.get('pid') == args.pid and latest.get('status') not in {'IDLE', 'FINISHED'}:
        raise RuntimeError('Another experiment is active or draining')
    snapshot_names = ['ufr-frame.status.json', 'ufr-fx-settings.status.json',
                      'ufr-memory.status.json', 'ufr-metal.status.json',
                      'ufr-resolution-guard-status.json']

    def snapshot(when):
        copied = []
        for name in snapshot_names:
            p = CONTAINER / name
            d = read_json(p)
            if d and d.get('pid') == args.pid:
                destination = out / f'{stem}-{when}-{name}'
                shutil.copy2(p, destination)
                copied.append(destination.name)
        return copied

    request = {'schema': 'ufr.game-fg.request.v1', 'pid': args.pid, 'tag': args.tag,
               'mode': 'present', 'frames': args.frames, 'seconds': args.seconds,
               'checks': int(args.checks), 'capture': int(args.capture),
               'producerFPS': 60, 'presentationMode': args.presentation_mode,
               'readinessLeadSourceIntervals': args.readiness_lead_source_intervals}
    record = {'schema': 'ufr.finite-game-fg-run.v1', 'startedAtUTC': datetime.datetime.now(datetime.timezone.utc).isoformat(),
              'processIdentity': identity, 'request': request, 'before': snapshot('before'),
              'power': subprocess.run(['pmset', '-g', 'batt'], text=True, capture_output=True).stdout,
              'diskBuildManifest': read_json(args.build_manifest),
              'controlledGap': None, 'qualityAccepted': False, 'sustained120Verified': False,
              'scope': 'Finite request transport, real terminal counters and optional externally induced pause; scene, pixels and sustained performance require separate review.'}
    record_path = out / f'{stem}-run.json'
    save_json(record_path, record)
    save_json(out / f'{stem}-request.json', request)
    encoded = json.dumps(request, separators=(',', ':')).encode()
    assert len(encoded) <= 1024
    staging = request_path.with_name(f'.ufr-fg-{args.pid}-{args.tag}.request')
    staging.write_bytes(encoded)
    os.replace(staging, request_path)
    deadline = time.monotonic() + args.seconds + 20
    previous_phase, last_print, last_rss = None, 0.0, 0.0
    rss = []
    result = None
    while time.monotonic() < deadline:
        now = time.monotonic()
        result = read_json(live)
        if now - last_rss >= 1:
            if process(args.pid) != identity:
                raise RuntimeError('Process identity changed during experiment')
            p = subprocess.run(['ps', '-p', str(args.pid), '-o', 'rss='], text=True, capture_output=True)
            rss.append({'monotonicSeconds': now, 'rssKiB': int(p.stdout.strip())})
            last_rss = now
        if result:
            assert result.get('pid') == args.pid and result.get('tag') == args.tag
            phase = result.get('status')
            if phase != previous_phase or now - last_print >= 5:
                print(json.dumps({k: result.get(k) for k in ['status', 'selected', 'completed', 'rejected', 'historyResetCount', 'failure']}), flush=True)
                last_print, previous_phase = now, phase
            idle_between_sources = (result.get('corePending') == 0 and
                                    result.get('completed') == result.get('selected') and
                                    not any(result.get('slotBusy') or [False, False]))
            if args.gap_ms and record['controlledGap'] is None and phase == 'ACTIVE' and \
                    result.get('selected', 0) >= args.gap_after_selected and idle_between_sources:
                assert process(args.pid) == identity
                gap = {'method': 'external SIGSTOP then SIGCONT in finally', 'requestedPauseMs': args.gap_ms,
                       'selectedBeforeAction': result.get('selected'),
                       'lastFinishedOrdinalBeforeAction': result.get('lastFinishedOrdinal'),
                       'historyResetCountBeforeAction': result.get('historyResetCount', 0),
                       'corePendingBeforeAction': result.get('corePending'),
                       'slotBusyBeforeAction': result.get('slotBusy'),
                       'observedRealSourceGapMustComeFromGameReport': True}
                record['controlledGap'] = gap
                save_json(record_path, record)
                start = time.monotonic()
                try:
                    os.kill(args.pid, signal.SIGSTOP)
                    time.sleep(args.gap_ms / 1000)
                finally:
                    os.kill(args.pid, signal.SIGCONT)
                gap.update(actualStopToContinueWallMs=(time.monotonic() - start) * 1000,
                           continueSent=True)
                save_json(record_path, record)
            if phase == 'FINISHED':
                break
        time.sleep(.1)
    record['after'] = snapshot('after')
    save_json(out / f'{stem}-rss-samples.json', rss)
    if result:
        destination = out / f'{stem}-terminal.json'
        shutil.copy2(live, destination)
        record['terminalReport'] = destination.name
        record['terminalSHA256'] = hashlib.sha256(destination.read_bytes()).hexdigest()
        record['terminalBytes'] = destination.stat().st_size
    for p in CONTAINER.glob(f'ufr-ui-alpha-fg-scan-{args.tag}-{args.pid}-g*.json'):
        shutil.copy2(p, out / f'{stem}-{p.name}')
    if result and result.get('outputReadback'):
        p = Path(result['outputReadback'])
        if p.parent != CONTAINER or p.stat().st_size != 504 * 315 * 3 * 4:
            raise RuntimeError('Unexpected output readback path/size')
        shutil.copy2(p, out / p.name)
        record['readback'] = p.name
    record['endedAtUTC'] = datetime.datetime.now(datetime.timezone.utc).isoformat()
    presentation = (result or {}).get('presentation', {})
    reset = (result or {}).get('lastHistoryReset') or {}
    reset_before = (record.get('controlledGap') or {}).get('historyResetCountBeforeAction', 0)
    reset_ok = (not args.gap_ms or ((result or {}).get('historyResetCount', 0) > reset_before and
                reset.get('reason') == 'source-time-gap' and
                reset.get('deltaTimeSeconds', 0) > .05 and
                presentation.get('presentedGeneratedFrames', 0) > 0))
    source_timing_complete = bool(result and result.get('sourceGPUTimed') == args.frames)
    record['sourceTimingComplete'] = source_timing_complete
    okay = bool(result and source_timing_complete and result.get('status') == 'FINISHED' and result.get('failure') is None and
                result.get('selected') == args.frames and result.get('completed') == result.get('selected') and
                result.get('rejected') == 0 and presentation.get('failure') is None and
                presentation.get('presentQueueGPUErrors') == 0 and presentation.get('producerGPUErrorSourceFrames') == 0 and
                presentation.get('presentedGeneratedFrames', 0) > 0 and presentation.get('presentedRealFrames', 0) > 0 and
                presentation.get('presentedCallbacks', 0) > 0 and
                presentation.get('presentQueueGPUCompleted') == presentation.get('presentedCallbacks') and
                presentation.get('presentedRealFrames', 0) + presentation.get('presentedGeneratedFrames', 0) == presentation.get('presentedCallbacks') and
                all(presentation.get(k) == 0 for k in ['skippedOrUnpresented', 'timingFailures', 'duplicateCallbacks',
                    'acquireFailures', 'producerAbandonedSourceFrames', 'presentationMetadataAbandoned',
                    'copyCompletionAbandoned']) and
                all(presentation.get(k) == 0 for k in ['ownAllocatedBytes', 'pendingPairs', 'borrowedSlots', 'queuedOriginals']) and
                presentation.get('submitting') is False and result.get('uiTemplateOwnAllocatedBytes') == 0 and
                result.get('corePending') == 0 and result.get('coreOwnAllocatedBytes') == 0 and
                (not args.gap_ms or record['controlledGap'] is not None) and reset_ok)
    record['finiteOperationNoFailure'] = okay
    save_json(record_path, record)
    print(json.dumps({'record': str(record_path), 'finiteOperationNoFailure': okay,
                      'presentation': {k: v for k, v in presentation.items() if not isinstance(v, list)}}), flush=True)
    return 0 if okay else 1


if __name__ == '__main__':
    raise SystemExit(main())
