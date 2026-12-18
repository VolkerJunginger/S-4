#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Test app-only MIDI registration in an isolated Launcher directory."""
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from link_control import Control, MidiHookUnavailable, main


class StandaloneTests(unittest.TestCase):
    def setUp(self):
        tree = tempfile.TemporaryDirectory()
        self.addCleanup(tree.cleanup)
        root = Path(tree.name).resolve()
        app = root / 'apps/link'
        app.mkdir(parents=True)
        self.own = app / 'libs4midi.so'
        self.own.touch()
        (app / 'APP-ONLY').touch()
        self.stock = root / 'apps/midi-routing/libs4midi.so'
        self.stock.parent.mkdir()
        self.stock.touch()
        self.factory = root / 'apps/factory/app.sh'
        self.factory.parent.mkdir()
        self.factory.touch()
        overlay = root / 'bin/s4-overlay'
        overlay.parent.mkdir()
        overlay.write_text('#!/bin/sh\n[ "$1" != prompt ] || echo Apply\n')
        overlay.chmod(0o755)
        env = patch.dict(os.environ, {'APP_DIR': str(app), 'APP_DATA': str(root / 'data/link'),
                         'LAUNCHER_ROOT': str(root), 'S4_LINK_RUN': str(root)})
        env.start()
        self.addCleanup(env.stop)
        self.control = Control()
        self.control.hook.parent.mkdir()
        main(['install'])

    def test_audio_does_not_claim_a_midi_hook(self):
        self.control.hook.symlink_to(self.stock)
        self.control.set('audio', 'on')
        cfg, warning = self.control.runtime_config()
        self.assertEqual(self.control.hook.resolve(), self.stock)
        self.assertEqual(warning, '')
        self.assertIn('--audio', self.control.args(cfg))
        self.assertNotIn('--midi-inject', self.control.args(cfg))

    def test_stock_launcher_start_stop_and_uninstall(self):
        self.control.set('sync', 'on')
        self.assertTrue(self.control.owns_midi_hook(self.control.hook))
        self.assertIn('--midi-inject', self.control.args(self.control.runtime_config()[0]))
        main(['uninstall'])
        self.assertFalse(self.control.hook.is_symlink())
        self.assertFalse(self.control.marker.exists())

    def test_stock_bluetooth_occupant_is_never_replaced(self):
        self.control.hook.symlink_to(self.stock)
        with self.assertRaises(MidiHookUnavailable):
            self.control.set('sync', 'on')
        self.assertEqual(self.control.hook.resolve(), self.stock)
        self.assertEqual(self.control.config()['sync'], 'off')

    def test_bluetooth_taking_the_stock_slot_keeps_link_audio(self):
        self.control.set('audio', 'on')
        self.control.set('sync', 'on')
        self.control.hook.unlink()
        self.control.hook.symlink_to(self.stock)
        cfg, warning = self.control.runtime_config()
        self.assertIn('Bluetooth MIDI', warning)
        self.assertIn('--audio', self.control.args(cfg))
        self.assertNotIn('--midi-inject', self.control.args(cfg))
        self.assertEqual(self.control.hook.resolve(), self.stock)
        self.assertEqual(self.control.config()['sync'], 'on')
        self.control.hook.unlink()
        self.assertEqual(self.control.runtime_config()[1], '')
        self.assertTrue(self.control.owns_midi_hook(self.control.hook))

    def test_upstream_provider_coexists_and_preserves_stock_on_uninstall(self):
        self.factory.write_text('# midi-provider: hooks/midi-provider\n')
        self.control.hook.symlink_to(self.stock)
        self.control.set('sync', 'on')
        self.assertEqual(self.control.provider.resolve(), self.own)
        self.assertEqual(self.control.hook.resolve(), self.stock)
        main(['uninstall'])
        self.assertFalse(self.control.provider.is_symlink())
        self.assertEqual(self.control.hook.resolve(), self.stock)

    def test_upstream_provider_does_not_replace_another_app(self):
        self.factory.write_text('# midi-provider: hooks/midi-provider\n')
        self.control.provider.symlink_to(self.stock)
        with self.assertRaises(MidiHookUnavailable):
            self.control.set('sync', 'on')
        main(['uninstall'])
        self.assertEqual(self.control.provider.resolve(), self.stock)


if __name__ == '__main__':
    unittest.main()
