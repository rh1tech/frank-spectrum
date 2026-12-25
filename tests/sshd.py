#!/usr/bin/env python3
"""An SFTP server for the tests, by asyncssh: sshd.py PORT FOLDER KIND. User me, password "p@ss word"; KIND: its key's.
SPDX-License-Identifier: GPL-3.0-or-later"""
import asyncio
import sys

import asyncssh

port, root, kind = int(sys.argv[1]), sys.argv[2], sys.argv[3]


class Server(asyncssh.SSHServer):
    def password_auth_supported(self):
        return True

    def validate_password(self, user, password):
        return (user, password) == ("me", "p@ss word")


async def main():
    await asyncssh.create_server(Server, "127.0.0.1", port, server_host_keys=[asyncssh.generate_private_key(kind)],
                                 sftp_factory=lambda chan: asyncssh.SFTPServer(chan, chroot=root.encode()))
    await asyncio.Event().wait()

asyncio.run(main())
