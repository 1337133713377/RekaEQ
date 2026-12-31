"""
Les quatre plugins installés, chargés par le vrai moteur de REKA (reka-host.exe), avec un faux Voicemeeter.

Copié par la CI dans reaper_mixer/tests du dépôt REKA, dont il reprend les outils. Windows seulement.
"""

import json
import os
from pathlib import Path

import pytest
from test_reka_host_native import FAKE_VM, _read_output, _wait, launcher

VST3 = Path(os.environ["CommonProgramFiles"]) / "VST3"
# Plugin → strip. Canaux du faux Voicemeeter : strip 1 = 2-3, strip 4 = 4-5.
PLACES = {"REKA Voice": 0, "REKA EQ": 1, "REKA Music": 3, "REKA Deck": 4}


def test_reka_trouve_les_plugins():
    from core.reka_host import scan_plugins

    names = {p.name.split(" (")[0] for p in scan_plugins()}
    assert set(PLACES) <= names, sorted(names)


def test_les_plugins_marchent_dans_reka(qapp, cfg, tmp_path):
    from core.reka_host import RekaHostController

    cfg["effects"]["host"] = "reka"
    out = tmp_path / "vm-out.txt"
    env = {"REKA_VOICEMEETER_DLL": str(FAKE_VM), "FAKE_VOICEMEETER_OUT": str(out)}
    chains = tmp_path / "chains.json"

    def controller():
        host = RekaHostController(cfg, launcher=launcher(tmp_path, env), chains_file=chains)
        host.command_failed.connect(errors.append)
        host.start()
        assert _wait(qapp, lambda: host.is_connected and host.engine_status.running, 60)
        return host

    def close(value, target):
        return abs(value - target) < 0.002

    errors: list[str] = []
    host = controller()
    try:
        for name, strip in PLACES.items():
            host.add_fx(strip, f"VST3:{VST3 / (name + '.vst3')}")
            assert _wait(qapp, lambda: len(host.strip_tracks[strip].fx) == 1 or errors, 30)
            assert not errors, errors
            fx = host.strip_tracks[strip].fx[0]
            assert fx.display_name.startswith(name) and fx.enabled

        # Le délai affiché par REKA est celui que les plugins annoncent (anti-bruit : 20 ms).
        assert _wait(qapp, lambda: 20 < host.strip_latency_ms(0) < 25, 10), host.strip_latency_ms(0)
        assert host.strip_latency_ms(1) == 0

        # Le son passe : l'égaliseur à plat et le Deck à l'arrêt rendent l'entrée telle quelle.
        def intact():
            v = _read_output(out)
            return all(close(v.get(c, -9), (c + 1) / 100) for c in (2, 3, 4, 5))
        assert _wait(qapp, intact, 20), _read_output(out)

        # Chaque fenêtre s'ouvre et se ferme.
        for strip in PLACES.values():
            host.toggle_fx_ui(strip, 0)
            _wait(qapp, lambda: False, 1.5)
            host.toggle_fx_ui(strip, 0)
            _wait(qapp, lambda: False, 0.3)
        assert not errors, errors
        assert host.is_connected and _wait(qapp, intact, 10)
        host.save_project()
        assert _wait(qapp, lambda: chains.is_file(), 10)
    finally:
        host.close(save_project=True)

    # Relance de REKA : tout revient avec ses réglages.
    saved = json.loads(chains.read_text(encoding="utf-8"))
    for name, strip in PLACES.items():
        assert saved["strips"][strip]["fx"][0]["state"], name
    host = controller()
    try:
        for name, strip in PLACES.items():
            assert _wait(qapp, lambda: len(host.strip_tracks[strip].fx) == 1, 30)
            assert host.strip_tracks[strip].fx[0].display_name.startswith(name)
        assert not errors, errors
    finally:
        host.close(save_project=False)
