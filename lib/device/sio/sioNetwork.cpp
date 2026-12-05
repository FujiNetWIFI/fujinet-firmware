#ifdef BUILD_ATARI

#include "sioNetwork.h"
#include "NParser.h"
#include "fnSystem.h"
#include "utils.h"

void sioNetwork::sio_process(const FujiSIOPacket &packet)
{
    // Before the base class, which NAKs any command it does not know.
    switch (packet.command())
    {
    case CMD::NET_GET_DSTATS_VALUE:
        sio_get_dstats_value(packet);
        return;
    case CMD::NET_HSIO_INDEX:
        sio_high_speed();
        SYSTEM_BUS.toggleBaudrate();
        return;
    default:
        break;
    }

    NDevice::processCommand(packet);
}

/**
 * Get DSTATS value for a given command.
 *
 * This command allows CIO programs to query the data direction
 * (DSTATS) for any network command.  The command code to query is
 * passed in DAUX1 (aux1).
 *
 * Returns a single byte:
 * - SIO_DIRECTION::NONE    0x00 (no payload)
 * - SIO_DIRECTION::READ    0x40 (FujiNet→Atari)
 * - SIO_DIRECTION::WRITE   0x80 (Atari→FujiNet)
 * - SIO_DIRECTION::INVALID 0xFF (invalid command)
 */
void sioNetwork::sio_get_dstats_value(const FujiSIOPacket &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);
    SYSTEM_BUS.transaction_send((uint8_t)
                                get_dstats_for_command((fujiCommandID_t) packet.param8(0)));
}

/**
 * Get the DSTATS value for a given network command.
 * DSTATS indicates the direction of data for a command:
 * - SIO_DIRECTION::NONE    0x00: No payload
 * - SIO_DIRECTION::READ    0x40: Payload from FujiNet to Atari
 * - SIO_DIRECTION::WRITE   0x80: Payload from Atari to FujiNet
 * - SIO_DIRECTION::INVALID 0xFF: Invalid/unknown command
 *
 * @param command The network command code (typically from aux1)
 * @return The DSTATS byte value for that command
 */
AtariSIODirection sioNetwork::get_dstats_for_command(fujiCommandID_t command)
{
    switch (command)
    {
    // No payload commands (0x00)
    case CMD::NET_CLOSE:
    case CMD::NET_PARSE:
    case CMD::NET_ACCEPT:
    case CMD::NET_CLOSE_CLIENT:
    case CMD::NET_SET_PARSER:
    case CMD::NET_TRANSLATION:
    case CMD::NET_SET_INT_RATE:
    case CMD::NET_SET_PARAMETER:
    case CMD::NET_SET_HTTP_MODE:
    case CMD::NET_GET_REMOTE:
        return SIO_DIRECTION::NONE;

    // Payload from FujiNet to Atari (0x40)
    case CMD::NET_HSIO_INDEX:
    case CMD::NET_READ:
    case CMD::NET_STATUS:
    case CMD::NET_GETCWD:
    case CMD::NET_TELL:
        return SIO_DIRECTION::READ;

    // Payload from Atari to FujiNet (0x80)
    case CMD::NET_OPEN:
    case CMD::NET_WRITE:
    case CMD::NET_CHDIR:
    case CMD::NET_QUERY:
    case CMD::NET_USERNAME:
    case CMD::NET_PASSWORD:
    case CMD::NET_RENAME:
    case CMD::NET_DELETE:
    case CMD::NET_LOCK:
    case CMD::NET_UNLOCK:
    case CMD::NET_MKDIR:
    case CMD::NET_RMDIR:
    case CMD::NET_SET_DESTINATION:
    case CMD::NET_SEEK:
    case CMD::NET_SET_EOL:
        return SIO_DIRECTION::WRITE;

    // Invalid/unknown command
    default:
        return SIO_DIRECTION::INVALID;
    }
}

void sioNetwork::fujidev_get_prefix(const FUJI_COMMAND_PACKET &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);
    std::string buffer = prefix + SYSTEM_BUS.nativeEOL();
    buffer.resize(256);
    SYSTEM_BUS.transaction_send(buffer);
}

void sioNetwork::fujidev_set_prefix(const FUJI_COMMAND_PACKET &packet)
{
    std::string prefix(256, 0);

    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);
    if (SYSTEM_BUS.transaction_get(prefix).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    util_devicespec_fix_9b((uint8_t *) prefix.data(), prefix.size());
    prefix.resize(strlen(prefix.c_str()));

    if (fujicore_set_prefix(prefix).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }
    SYSTEM_BUS.transaction_success();
}

/**
 * NET_QUERY, with the query flags DAUX2 carries on SIO.
 */
void sioNetwork::fujidev_set_query(const FUJI_COMMAND_PACKET &packet)
{
    std::string query(256, 0);

    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);
    if (SYSTEM_BUS.transaction_get(query).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }
    query.resize(strlen(query.c_str()));
    query = SYSTEM_BUS.nativeTextToUnicode(query);

    // Checked after the payload is drained, otherwise the bus desyncs.
    if (_parser == nullptr)
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    if (fujicore_set_query(query, packet.param8(1)).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    SYSTEM_BUS.transaction_success();
}

void sioNetwork::fujidev_read(const FUJI_COMMAND_PACKET &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    uint16_t num_bytes = packet.param(0);

    if (!num_bytes)
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    ByteBuffer buf;
    if (fujicore_read(buf, num_bytes).is_error())
    {
        // The Atari reads a data frame after ERROR too; without one SIOV waits out DTIMLO.
        buf.assign(num_bytes, 0);
        SYSTEM_BUS.transaction_send(buf, true);
        return;
    }

    // An SIO data frame carries no length: the Atari takes exactly num_bytes, so pad a short read.
    buf.resize(num_bytes, 0);
    SYSTEM_BUS.transaction_send(buf);
}

void sioNetwork::fujidev_seek(const FUJI_COMMAND_PACKET &packet)
{
    u24le_t offset;

    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);
    if (SYSTEM_BUS.transaction_get(&offset, sizeof(offset)).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    if (fujicore_seek(offset).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    SYSTEM_BUS.transaction_success();
}

void sioNetwork::fujidev_tell(const FUJI_COMMAND_PACKET &packet)
{
    u24le_t offset;

    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    if (_parser != nullptr)
        offset = fujicore_tell();

    SYSTEM_BUS.transaction_send(&offset, sizeof(offset));
}

// XIO 252 puts the mode in aux2; aux1 is the IOCB mode.
size_t sioNetwork::parser_mode_param(const FUJI_COMMAND_PACKET &) const
{
    return 1;
}

#endif /* BUILD_ATARI */
