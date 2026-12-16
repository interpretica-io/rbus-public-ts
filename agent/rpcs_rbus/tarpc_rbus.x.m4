/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief RPC of the rbus-ts agent library
 *
 * Add this file to the rpcxdr definitions of the engine platform and of the
 * agent platform (see conf/builder.conf).
 */

/* rbus_rt_connect(): connect to an rtrouted Unix socket. */
struct tarpc_rbus_rt_connect_in {
    struct tarpc_in_arg common;

    string          path<>;
};

struct tarpc_rbus_rt_connect_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_int       fd;         /* the connected socket, or -1 */
    tarpc_int       err;        /* errno of connect(), 0 on success */
};

/* rbus_rt_send(): send bytes, waiting at most timeout_ms for the peer to
 * take them. */
struct tarpc_rbus_rt_send_in {
    struct tarpc_in_arg common;

    tarpc_int       fd;
    uint8_t         data<>;
    tarpc_int       timeout_ms;
};

struct tarpc_rbus_rt_send_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_uint      sent;       /* bytes the socket took */
    tarpc_bool      timed_out;  /* the peer did not read in time */
    tarpc_int       err;        /* errno of a failed send, or 0 */
};

/* rbus_rt_recv(): read one rtMessage frame. Frames on other topics are
 * skipped when want_topic is not empty. */
struct tarpc_rbus_rt_recv_in {
    struct tarpc_in_arg common;

    tarpc_int       fd;
    tarpc_int       timeout_ms;
    string          want_topic<>;
};

struct tarpc_rbus_rt_recv_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_bool      got;        /* a frame was read */
    tarpc_bool      closed;     /* the peer closed the connection */
    tarpc_bool      bad_frame;  /* the bytes were not an rtMessage frame */
    tarpc_uint      seq;
    tarpc_uint      flags;
    tarpc_uint      control;
    tarpc_uint      skipped;    /* frames on other topics */
    tarpc_bool      has_times;  /* the header has the MSG_ROUNDTRIP_TIME block */
    uint64_t        t3;         /* T3, the time the router dispatched it */
    string          topic<>;
    string          reply<>;
    uint8_t         payload<>;
};

/* rbus_rt_drain(): read and count frames for duration_ms. */
struct tarpc_rbus_rt_drain_in {
    struct tarpc_in_arg common;

    tarpc_int       fd;
    tarpc_int       duration_ms;
};

struct tarpc_rbus_rt_drain_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_uint      frames;
    uint64_t        bytes;
    tarpc_bool      closed;
};

/* rbus_client_get(): rbus_open() + rbus_get() + rbus_close() of the real
 * librbus, loaded from libdir, in a child process with a deadline. */
struct tarpc_rbus_client_get_in {
    struct tarpc_in_arg common;

    string          libdir<>;
    string          name<>;
    tarpc_int       timeout_ms;
};

struct tarpc_rbus_client_get_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_int       open_rc;    /* rbusError_t of rbus_open() */
    tarpc_int       get_rc;     /* rbusError_t of rbus_get() */
    tarpc_bool      timed_out;  /* no answer before the deadline */
    tarpc_bool      crashed;    /* the child was killed by a signal */
    tarpc_int       signo;
    string          value<>;    /* rbusValue_ToString() of the value */
};

/* rbus_path_stat(): lstat() of a path. TE's own stat RPC is not in every
 * RPC provider, and tapi_fs does not list sockets. */
struct tarpc_rbus_path_stat_in {
    struct tarpc_in_arg common;

    string          path<>;
};

struct tarpc_rbus_path_stat_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_bool      exists;
    tarpc_bool      is_sock;
    tarpc_uint      mode;       /* st_mode as the kernel gives it */
    tarpc_uint      uid;
    tarpc_uint      gid;
    uint64_t        size;
};

/* rbus_plant(): as the agent's user, make @a dir (0755) if it does not
 * exist, then put an entry at <dir>/<pid>_1 for each of the next @a count
 * process IDs of the system (from /proc/sys/kernel/ns_last_pid): a
 * symbolic link to @a target when @a fifo is false, a FIFO otherwise.
 * These are the names rbus_open() writes its marker at. */
struct tarpc_rbus_plant_in {
    struct tarpc_in_arg common;

    string          dir<>;
    string          target<>;
    tarpc_int       count;
    tarpc_bool      fifo;
};

struct tarpc_rbus_plant_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_int       first_pid;
    tarpc_int       planted;
    tarpc_uint      dir_uid;
};

/* rbus_rm_tree(): remove a directory and what it holds, without following
 * links. A missing path is not an error. */
struct tarpc_rbus_rm_tree_in {
    struct tarpc_in_arg common;

    string          path<>;
};

struct tarpc_rbus_rm_tree_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
};

/* rbus_dir_scan(): lstat() of every entry of a directory, without
 * following links: how many of each type, and how many @a uid owns. */
struct tarpc_rbus_dir_scan_in {
    struct tarpc_in_arg common;

    string          path<>;
    tarpc_uint      uid;
};

struct tarpc_rbus_dir_scan_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_bool      exists;     /* the directory exists */
    tarpc_int       regular;
    tarpc_int       links;
    tarpc_int       fifos;
    tarpc_int       other;
    tarpc_int       of_uid;     /* entries that @a uid owns */
};

/* rbus_rm_prefix(): rbus_rm_tree() of every entry of @a dir whose name
 * starts with @a prefix. Returns how many it removed. */
struct tarpc_rbus_rm_prefix_in {
    struct tarpc_in_arg common;

    string          dir<>;
    string          prefix<>;
};

struct tarpc_rbus_rm_prefix_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_int       removed;
};

/* rbus_proc_owners(): the UIDs of every process, from /proc. */
struct tarpc_rbus_proc_entry {
    tarpc_int       pid;
    tarpc_uint      ruid;
    tarpc_uint      euid;
    tarpc_uint      suid;
    tarpc_uint      fsuid;
    string          name<>;
};

struct tarpc_rbus_proc_owners_in {
    struct tarpc_in_arg common;
};

struct tarpc_rbus_proc_owners_out {
    struct tarpc_out_arg common;

    tarpc_int       retval;
    tarpc_bool      no_proc;    /* the agent has no /proc */
    struct tarpc_rbus_proc_entry procs<>;
};

program rbus
{
    version ver0
    {
        RPC_DEF(rbus_rt_connect)
        RPC_DEF(rbus_rt_send)
        RPC_DEF(rbus_rt_recv)
        RPC_DEF(rbus_rt_drain)
        RPC_DEF(rbus_client_get)
        RPC_DEF(rbus_proc_owners)
        RPC_DEF(rbus_path_stat)
        RPC_DEF(rbus_plant)
        RPC_DEF(rbus_rm_tree)
        RPC_DEF(rbus_dir_scan)
        RPC_DEF(rbus_rm_prefix)
    } = 1;
} = 53;
