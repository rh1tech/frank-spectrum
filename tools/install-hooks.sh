#!/bin/bash
#
# frank-spectrum — A cycle-accurate ZX Spectrum for the FRANK RP2350 boards
#
# Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
# https://github.com/rh1tech/frank-spectrum
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Installs the repository's git hooks (once per clone): commit-msg,
# applypatch-msg, pre-commit and pre-push refuse files and history that credits an AI
# (tools/check-attribution.sh).

set -e
cd "$(git rev-parse --show-toplevel)"
git config core.hooksPath .githooks
chmod +x .githooks/* tools/check-attribution.sh
echo "core.hooksPath = .githooks"
./tools/check-attribution.sh --self-test
