#pragma once

// SFTP v3 client over an SSH "sftp" subsystem channel, for reading.
// Drives Ssh's channel I/O; all blocking,
// called from the OSD/main thread.


#include "Ssh.h"

typedef void (*RemoteListCb)(void* ctx, const char* name, bool isDir, uint32_t size);

class Sftp {
public:
    // the next bytes of a file; false: no more of them
    typedef bool (*Sink)(void* ctx, const uint8_t* p, uint32_t n, uint32_t total);
    Sftp();
    ~Sftp();

    // Bring up SSH (KEX + password auth + sftp subsystem) and SFTP INIT.
    bool connect(const char* host, uint16_t port, const char* user, const char* pass);

    bool listStream(const std::string& path, RemoteListCb cb, void* ctx);
    bool cwd(const std::string& path);
    std::string cwdPath() const { return cur_dir; }
    bool get(const std::string& remote, Sink sink, void* ctx);
    void disconnect();

private:
    Ssh         ssh;
    int         chan;
    uint32_t    next_id;
    std::string cur_dir;
    std::string host_;     // remote host, for the listing-cache namespace (cacheId)
    bool        up;

    // Build an absolute remote path from a possibly-relative `name`.
    std::string absPath(const std::string& name) const;

    // Send a framed SFTP packet (type + body) over the channel.
    bool sendPacket(uint8_t type, const std::string& body);
    // Receive one framed SFTP packet: out_type + out_body. Returns false on error.
    bool recvPacket(uint8_t& out_type, std::string& out_body, uint32_t timeout_ms = 12000);
    // Read exactly n bytes off the SSH channel into buf.
    bool readChan(uint8_t* buf, size_t n, uint32_t timeout_ms);

    bool realpath(const std::string& path, std::string& resolved);
    uint32_t statSize(const std::string& path, bool& isDir, bool& ok);
};

