#!/usr/bin/env python3
"""Fail when firmware baseline, simulator identity or release coverage drift apart."""
import json
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]

def validate(root=ROOT):
    config = json.loads((root/'tools/upstream/baseline.json').read_text())
    source = subprocess.check_output(['git','show',config['commit']+':CMakeLists.txt'],cwd=root,text=True)
    version = re.search(r'set\(PROJECT_VER\s+"([^"]+)"\)',source)[1]
    assert version == config['sourceVersion'], 'Pinned commit/version mismatch'
    current = re.search(r'set\(PROJECT_VER\s+"([^"]+)"\)',(root/'CMakeLists.txt').read_text())[1]
    assert current == config['sourceVersion'], 'Advance upstream baseline together with firmware version'
    js = (root/'sim/upstream.js').read_text()
    for key,value in [('sourceVersion',version),('sourceCommit',config['commit']),('releaseVersion',config['reviewedRelease'])]:
        assert f'{key}: "{value}"' in js, f'Simulator {key} is stale'
    coverage = json.loads((root/'tools/upstream/coverage.json').read_text())
    # Releases published as binaries only, ahead of the merged source: tracked from release
    # notes, never counted as merged. The newest one is the reviewed release.
    ahead = coverage.get('awaitingSource', [])
    if ahead:
        assert coverage['sourceAvailable'] and coverage['release'] == config['sourceVersion'], \
            'Items must describe the merged source when later releases await source'
        assert ahead[-1]['release'] == config['reviewedRelease'], 'Release coverage is stale'
        for entry in ahead:
            assert entry['items'], f"No items tracked for {entry['release']}"
            assert all(x['firmware'] == 'awaiting-source' for x in entry['items']), \
                'Unpublished source cannot be marked merged'
            assert not any('source-verified' in x[k] for x in entry['items'] for k in ('classic', 'valet')), \
                'Do not label notes-based layout as source verified'
        listed = re.search(r'awaitingSource: Object\.freeze\(\[([^\]]*)\]\)', js)
        assert listed and re.findall(r'"([^"]+)"', listed[1]) == [x['release'] for x in ahead], \
            'Simulator list of releases awaiting source is stale'
    else:
        assert coverage['release'] == config['reviewedRelease'], 'Release coverage is stale'
    assert coverage['defaultDecision'] == 'accept-all-when-source-available'
    assert coverage['items'], 'No release items tracked'
    prototype = re.search(r'prototypeVersion: "([^"]+)"', js)[1]
    expected_prototype = config['sourceVersion'] if coverage['sourceAvailable'] else config['reviewedRelease']
    assert prototype == expected_prototype, 'Prototype identity is stale'
    if not coverage['sourceAvailable']:
        assert 'prototypeBasis: "release-notes"' in js, 'Do not label notes-based layout as source verified'
        assert all(x['firmware'] == 'awaiting-source' for x in coverage['items']), 'Unpublished source cannot be marked merged'
    ids = set()
    for item in coverage['items'] + [x for entry in ahead for x in entry['items']]:
        assert item['id'] not in ids, 'Duplicate coverage item'
        ids.add(item['id'])
        assert all(item.get(k) for k in ('change','firmware','classic','valet')), 'Missing implementation disposition'
    assert config['policy'] == 'merge-all-add-valet'
    assert re.search(r'src="upstream\.js(?:\?[^"\s]*)?"', (root/'sim/index.html').read_text())
    print(f"Baseline {version}@{config['commit'][:8]}, release {config['reviewedRelease']}, both simulator tabs and {len(ids)} release items consistent"
          + (f"; awaiting source: {', '.join(x['release'] for x in ahead)}" if ahead else ''))

if __name__ == '__main__':
    validate()
