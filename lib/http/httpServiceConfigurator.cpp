#include "httpServiceConfigurator.h"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifdef ESP_PLATFORM
#include <esp_system.h>
#endif

#include "../../include/debug.h"

#include "printer.h"
#include "fujiDevice.h"
#ifdef BUILD_ATARI
#include "sio/sioFuji.h"
#endif /* BUILD_ATARI */

#include "fnSystem.h"
#include "fnConfig.h"
#include "bus.h"

#include "utils.h"


#ifdef BUILD_APPLE
#include "iwm/printerlist.h"
#include "iwm/iwmFuji.h"
#define PRINTER_CLASS iwmPrinter
#endif /* BUILD_APPLE */

bool udpactivate = false;

// TODO: This was copied from another source and needs some bounds-checking!
char *fnHttpServiceConfigurator::url_decode(char *dst, const char *src, size_t dstsize)
{
    char a = 0, b = 0;
    size_t i = 0;
#ifdef ESP_PLATFORM // TODO merge

    while (*src && i++ < dstsize)
#else
    size_t j = 0;

    while (*src && i++ < dstsize && j++ < dstsize)
#endif
    {
        if ((*src == '%') &&
            ((a = src[1]) && (b = src[2])) &&
            (isxdigit(a) && isxdigit(b)))
        {
            if (a >= 'a')
                a -= 'a' - 'A';
            if (a >= 'A')
                a -= ('A' - 10);
            else
                a -= '0';
            if (b >= 'a')
                b -= 'a' - 'A';
            if (b >= 'A')
                b -= ('A' - 10);
            else
                b -= '0';
            *dst++ = 16 * a + b;
#ifdef ESP_PLATFORM
            src += 3;
#else
            src += 3; j += 2;
#endif
        }
        else if (*src == '+')
        {
            *dst++ = ' ';
            src++;
        }
        else
        {
            *dst++ = *src++;
        }
    }
    *dst++ = '\0';

    return dst;
}

std::map<std::string, std::string> fnHttpServiceConfigurator::parse_postdata(const char *postdata, size_t postlen)
{
    size_t i;
    enum _state
    {
        STATE_SEARCH_ENDKEY,
        STATE_SEARCH_ENDVALUE
    };

    _state s = STATE_SEARCH_ENDKEY;

    size_t iKey = 0;
    size_t iVal = 0;

    std::string sKey;
    std::string sVal;

    std::map<std::string, std::string> results;

    for (i = 0; i < postlen; i++)
    {
        char c = postdata[i];
        switch (s)
        {
        case STATE_SEARCH_ENDKEY:
            if (c == '=')
            {
                sKey.clear();
                sKey.append(postdata + iKey, i - iKey);
                Debug_printf("key=\"%s\"\n", sKey.c_str());

                iVal = i + 1;
                s = STATE_SEARCH_ENDVALUE;
            }
            break;
        case STATE_SEARCH_ENDVALUE:
            if (c == '&' || c == '\0' || i == postlen - 1)
            {
                sVal.clear();
                sVal.append(postdata + iVal, (i == postlen - 1) ? postlen - iVal : i - iVal);
                Debug_printf("value=\"%s\"\n", sVal.c_str());

                results[sKey] = sVal;
                iKey = ++i;
                s = STATE_SEARCH_ENDKEY;
            }
            break;
        }
    }

    return results;
}

static std::string url_decode_string(const std::string &encoded)
{
    if (encoded.empty())
        return encoded;

    std::string decoded(encoded.size() + 1, '\0');
    fnHttpServiceConfigurator::url_decode(&decoded[0], encoded.c_str(), encoded.size());
    decoded.resize(strlen(decoded.c_str()));
    return decoded;
}

std::map<std::string, std::string> fnHttpServiceConfigurator::parse_postdata_decoded(const char *postdata, size_t postlen)
{
    std::map<std::string, std::string> results;

    for (std::pair<const std::string, std::string> &kv : parse_postdata(postdata, postlen))
        results[url_decode_string(kv.first)] = url_decode_string(kv.second);

    return results;
}

/* Activate NetStream mode after all settings saved */
void netstream_activate()
{
#ifdef BUILD_ATARI
    SYSTEM_BUS.setStreamHostWithOptions(
        Config.get_network_netstream_host().c_str(),
        Config.get_network_netstream_port(),
        (Config.get_network_netstream_mode() == 0) ? 0 : 1,
        Config.get_network_netstream_register());
#endif /* ATARI */
#ifdef BUILD_LYNX
    SYSTEM_BUS.setStreamHostWithOptions(
        Config.get_network_netstream_host().c_str(),
        Config.get_network_netstream_port(),
        (Config.get_network_netstream_mode() == 0) ? 0 : 1,
        Config.get_network_netstream_register(),
        true);
#endif /* LYNX */
}

void fnHttpServiceConfigurator::config_hsio(std::string hsioindex)
{
#ifdef BUILD_ATARI
    Debug_printf("New HSIO index value: %s\n", hsioindex.c_str());

    int index = atoi(hsioindex.c_str());

    // get HSIO index and HSIO mode
    if (index < -1 || (index > 10 && index != 16)) // accepted valued: -1 (HSIO disabled), 0 .. 10, 16
    {
        Debug_printf("Bad HSIO index value: %s\n", hsioindex.c_str());
        return;
    }

    SYSTEM_BUS.setHighSpeedIndex(index);
    // Store our change in Config
    Config.store_general_hsioindex(index);
    Config.save();
#endif /* BUILD_ATARI */
}


void fnHttpServiceConfigurator::config_timezone(std::string timezone)
{
    Debug_printf("New timezone value: %s\n", timezone.c_str());

    // Store our change in Config
    Config.store_general_timezone(timezone.c_str());
    // Update the system timezone variable
    fnSystem.update_timezone(timezone.c_str());
    // Save change
    Config.save();
}

void fnHttpServiceConfigurator::config_hostname(std::string hostname)
{
#ifndef ESP_PLATFORM
    util_string_trim(hostname); // TODO trim earlier
#endif
    Debug_printf("New hostname value: %s\n", hostname.c_str());

    // Store our change in Config
    Config.store_general_devicename(hostname.c_str());
    // Update the hostname variable
    fnSystem.update_hostname(hostname.c_str());
    // Save change
    Config.save();
}

void fnHttpServiceConfigurator::config_rotation_sounds(std::string rotation_sounds)
{
    Debug_printf("New rotation sounds value: %s\n", rotation_sounds.c_str());

    // Store our change in Config
    Config.store_general_rotation_sounds(util_string_value_is_true(rotation_sounds));
    // Save change
    Config.save();
}

void fnHttpServiceConfigurator::config_enable_config(std::string enable_config)
{
    Debug_printf("New CONFIG enable value: %s\n", enable_config.c_str());

    // Store our change in Config
    Config.store_general_config_enabled(util_string_value_is_true(enable_config));
    // Save change
    Config.save();
}

void fnHttpServiceConfigurator::config_status_wait_enable(std::string status_wait_enable)
{
    Debug_printf("New status_wait_enable value: %s\n", status_wait_enable.c_str());
    // Store our change in Config
    Config.store_general_status_wait_enabled(util_string_value_is_true(status_wait_enable));
    // Save change
    Config.save();
}

void fnHttpServiceConfigurator::config_printer_enabled(std::string printer_enabled)
{
    Debug_printf("New Printer Enable Value: %s\n",printer_enabled.c_str());

    // Store
    Config.store_printer_enabled(atoi(printer_enabled.c_str()));
    // Save
    Config.save();
}

void fnHttpServiceConfigurator::config_ipp_enabled(std::string enabled)
{
    Config.store_ipp_enabled(util_string_value_is_true(enabled));
    Config.save();
}

void fnHttpServiceConfigurator::config_ipp_endpoint(std::string printerUri)
{
    // The user supplies the complete IPP printer URI, including its resource path.
    if (printerUri.size() > 192 ||
        (!printerUri.empty() && (printerUri.compare(0, 6, "ipp://") != 0 ||
         printerUri.find('/', 6) == std::string::npos ||
         printerUri.find_first_of("?#@ \r\n\t") != std::string::npos)))
    {
        Debug_println("Ignoring invalid IPP printer URI");
        return;
    }
    Config.store_ipp_endpoint(printerUri);
    Config.save();
}

void fnHttpServiceConfigurator::config_modem_enabled(std::string modem_enabled)
{
    Debug_printf("New Modem Enable Value: %s\n",modem_enabled.c_str());

    // Store
    Config.store_modem_enabled(atoi(modem_enabled.c_str()));
    // Save*
    Config.save();
}

void fnHttpServiceConfigurator::config_modem_sniffer_enabled(std::string modem_sniffer_enabled)
{
    Debug_printf("New Modem Sniffer Enable Value: %s\n",modem_sniffer_enabled.c_str());

    // Store
    Config.store_modem_sniffer_enabled(atoi(modem_sniffer_enabled.c_str()));
    // Save*
    Config.save();
}

void fnHttpServiceConfigurator::config_modem_connect_delay_ms(std::string modem_connect_delay_ms)
{
    Debug_printf("New Modem Connect Delay Value: %s\n", modem_connect_delay_ms.c_str());

    // Store
    Config.store_modem_connect_delay_ms(strtoul(modem_connect_delay_ms.c_str(), nullptr, 10));
    // Save*
    Config.save();
}

void fnHttpServiceConfigurator::config_boot_mode(std::string boot_mode)
{
    Debug_printf("New CONFIG Boot Mode value: %s\n", boot_mode.c_str());

    // Store our change in Config
    Config.store_general_boot_mode(atoi(boot_mode.c_str()));
    // Save change
    Config.save();
}

void fnHttpServiceConfigurator::config_cassette_enabled(std::string cassette_enabled)
{
    Debug_printf("New Cassette Enable Value: %s\n",cassette_enabled.c_str());

    // Store
    Config.store_cassette_enabled(atoi(cassette_enabled.c_str()));
    // Save*
    Config.save();
}

void fnHttpServiceConfigurator::config_cassette_play(std::string play_record)
{
#ifdef BUILD_ATARI
    // call the cassette buttons function passing play_record.c_str()
    // find cassette via thefuji object?
    Debug_printf("New play/record button value: %s\n", play_record.c_str());
    bool isRecord = util_string_value_is_true(play_record);
    SYSTEM_BUS.platformFuji->cassette()->set_buttons(isRecord);
    Config.store_cassette_buttons(isRecord);

    Config.save();
#endif /* ATARI */
}

void fnHttpServiceConfigurator::config_cassette_resistor(std::string resistor)
{
#ifdef BUILD_ATARI
    bool isPullDown = util_string_value_is_true(resistor);
    SYSTEM_BUS.platformFuji->cassette()->set_pulldown(isPullDown);
    Config.store_cassette_pulldown(isPullDown);

    Config.save();
#endif /* ATARI */
}

void fnHttpServiceConfigurator::config_cassette_rewind()
{
#ifdef BUILD_ATARI
    Debug_printf("Rewinding cassette.\n");
    SYSTEM_BUS.getCassette()->request_rewind_to_start();

    Config.save();
#endif /* ATARI */
}

// Rewind by N seconds of tape time. Anything but a positive integer that fits in 32 bits is ignored.
void fnHttpServiceConfigurator::config_cassette_rewind_seconds(const std::string &seconds)
{
#ifdef BUILD_ATARI
    errno = 0;
    char *end = nullptr;
    const unsigned long value = strtoul(seconds.c_str(), &end, 10);

    if (seconds.empty() || seconds[0] == '-' || end == seconds.c_str() || *end != '\0' || errno == ERANGE ||
        value == 0 || value > UINT32_MAX)
    {
        Debug_printf("rewind_seconds: invalid value '%s', ignored\n", seconds.c_str());
        return;
    }

    Debug_printf("Rewinding cassette by %lu second(s).\n", value);
    SYSTEM_BUS.getCassette()->request_rewind_seconds(static_cast<uint32_t>(value));
#endif /* ATARI */
}

void fnHttpServiceConfigurator::config_netstream(std::string hostname)
{
    int port = 0;
    std::string delim = ":";

    // Turn off if hostname is STOP
    if (hostname.compare("STOP") == 0)
    {
        Debug_println("NetStream Stop Request");
#ifdef BUILD_ATARI
        SYSTEM_BUS.setStreamHostWithOptions("STOP", port, 0, false);
#endif /* ATARI */
#ifdef BUILD_LYNX
        SYSTEM_BUS.setStreamHost("STOP", port);
#endif /* LYNX */
        Config.store_netstream_host("");
        Config.store_netstream_port(0);
        Config.store_netstream_mode(0);
        Config.store_netstream_register(false);
        Config.save();

        return;
    }
    // Get the port from the hostname
    if (hostname.find(delim) != std::string::npos)
        port = stoi(hostname.substr(hostname.find(delim)+1));
    else
        port = 5004; // Default to MIDI port of 5004

    // Get the hostname
    std::string newhostname = hostname.substr(0, hostname.find(delim));

    Debug_printf("Set NetStream host: %s\n", newhostname.c_str());
    Debug_printf("Set NetStream port: %d\n", port);

    // Update the host ip variable
    Config.store_netstream_host(newhostname.c_str());
    Config.store_netstream_port(port);
    Config.save();
    udpactivate = true;
}

void fnHttpServiceConfigurator::config_netstream_mode(std::string mode)
{
    util_string_tolower(mode);
    int net_mode = (mode == "tcp" || mode == "1") ? 1 : 0;

    Debug_printf("NetStream mode set to %s\n", net_mode == 1 ? "TCP" : "UDP");
    Config.store_netstream_mode(net_mode);
    Config.save();
    udpactivate = true;
}

void fnHttpServiceConfigurator::config_netstream_register(std::string enable)
{
    bool is_enabled = util_string_value_is_true(enable);
    Debug_printf("NetStream REGISTER %s\n", is_enabled ? "enabled" : "disabled");
    Config.store_netstream_register(is_enabled);
    Config.save();
    udpactivate = true;
}

int printer_number_from_string(std::string printernumber)
{
    // Take the last char in the 'printernumber' string and turn it into a digit
    int pn = 1;
    char pc = printernumber[printernumber.length() - 1];

    if (pc >= '0' && pc <= '9')
        pn = pc - '0';

    return pn;
}

void fnHttpServiceConfigurator::config_printer_model(std::string printernumber, std::string printermodel)
{
    int pn = printer_number_from_string(printernumber);

#ifndef ESP_PLATFORM
    Debug_printf("config_printer_model(%s,%s)\r\n", printernumber.c_str(), printermodel.c_str());
#endif

    // Only handle 1 printer for now
    if (pn != 1)
    {
        Debug_printf("config_printer invalid printer %d\n", pn);
        return;
    }

    PRINTER_CLASS::printer_type t = PRINTER_CLASS::match_modelname(printermodel);
    if (t == PRINTER_CLASS::printer_type::PRINTER_INVALID)
    {
        Debug_printf("Unknown printer type: \"%s\"\n", printermodel.c_str());
        return;
    }
    Debug_printf("config_printer changing printer %d type to %d\n", pn, t);
    // Store our change in Config
    Config.store_printer_type(pn - 1, t);
    // Store our change in the printer list
    fnPrinters.set_type(0, t);
    // Tell the printer to change its type
    fnPrinters.get_ptr(0)->set_printer_type(t);

    Config.save();
}

void fnHttpServiceConfigurator::config_printer_port(std::string printernumber, std::string printerport)
{
    int pn = printer_number_from_string(printernumber);

#ifndef ESP_PLATFORM
    Debug_printf("config_printer_port(%s,%s)\r\n", printernumber.c_str(), printerport.c_str());
#endif

    // Only handle 1 printer for now
    if (pn != 1)
    {
        Debug_printf("config_printer invalid printer %d\n", pn);
        return;
    }

    int port = -1;
    char pc = printerport[0];
    if (pc >= '0' && pc <= '9')
        port = pc - '1'; // change to 0 based index

    if (port < 0 || port > 3)
    {
        Debug_printf("Bad printer port number: %d\n", port);
        return;
    }
    Debug_printf("config_printer changing printer %d port to %d\n", pn, port);
    // Store our change in Config
    Config.store_printer_port(pn - 1, port);
    // Store our change in the printer list
    fnPrinters.set_port(0, port);
#ifdef BUILD_ATARI
    // Tell the SIO daisy chain to change the device ID for this printer
    SYSTEM_BUS.assignFujiIDToDevice(fnPrinters.get_ptr(0),
                                    (fujiDeviceID_t) (FUJI_DEVICEID::PRINTER + port));
#endif

    Config.save();
}

void fnHttpServiceConfigurator::config_encrypt_passphrase_enabled(std::string encrypt_passphrase_enabled)
{
    Debug_printf("encrypt_passphrase_enabled Enable Value: %s\n", encrypt_passphrase_enabled.c_str());
    Config.store_general_encrypt_passphrase(atoi(encrypt_passphrase_enabled.c_str()));
    Config.save();
}

void fnHttpServiceConfigurator::config_apetime_enabled(std::string enabled)
{
    Debug_printf("New APETIME Enable Value: %s\n", enabled.c_str());
    Config.store_apetime_enabled(atoi(enabled.c_str()));
    Config.save();
}

void fnHttpServiceConfigurator::config_cpm_enabled(std::string cpm_enabled)
{
    Debug_printf("New CP/M Enable Value: %s\n", cpm_enabled.c_str());
    Config.store_cpm_enabled(atoi(cpm_enabled.c_str()));
    Config.save();
}

void fnHttpServiceConfigurator::config_cpm_ccp(std::string cpm_ccp)
{
    // Use $ as a flag to reset to default CCP since empty field never gets to here
    if ( !strcmp(cpm_ccp.c_str(), "$") )
    {
        Debug_printf("Set CP/M CCP File to DEFAULT\n");
        Config.store_ccp_filename("");
    }
    else
    {
        Debug_printf("Set CP/M CCP File: %s\n", cpm_ccp.c_str());
        Config.store_ccp_filename(cpm_ccp.c_str());
    }
    Config.save();
}

void fnHttpServiceConfigurator::config_ng(std::string config_ng)
{
    Debug_printf("New CONFIG-NG value: %s\n", config_ng.c_str());

    // Store our change in Config
    Config.store_general_config_ng(atoi(config_ng.c_str()));
    // Save change
    Config.save();
}

void fnHttpServiceConfigurator::config_alt_filename(std::string alt_cfg)
{
    // Use $ as a flag to reset to default since empty field never gets to here
    if ( !strcmp(alt_cfg.c_str(), "$") )
    {
        Debug_printf("Set CONFIG boot disk to DEFAULT\n");
        Config.store_config_filename("");
    }
    else
    {
        Debug_printf("Set Alternate CONFIG boot disk: %s\n", alt_cfg.c_str());
        Config.store_config_filename(alt_cfg.c_str());
    }
    Config.save();
}

#ifndef ESP_PLATFORM
void fnHttpServiceConfigurator::config_serial(std::string port, std::string baud, std::string command, std::string proceed)
{
    Debug_printf("Set serial: %s,%s,%s,%s\n", port.c_str(), baud.c_str(), command.c_str(), proceed.c_str());

    bool update_serial = false;

    // update settings
    if (!port.empty())
    {
        Config.store_serial_port(port.c_str());
        update_serial = true;
    }
    if (!baud.empty())
    {
        Config.store_serial_baud((fnConfig::serial_command_pin)atoi(baud.c_str()));
        update_serial = true;
    }
    if (!command.empty())
    {
        Config.store_serial_command((fnConfig::serial_command_pin)atoi(command.c_str()));
        update_serial = true;
    }
    if (!proceed.empty())
    {
        Config.store_serial_proceed((fnConfig::serial_proceed_pin)atoi(proceed.c_str()));
        update_serial = true;
    }

    if (update_serial)
    {
        Config.save();
    }
}
#elif defined(BUILD_RS232)
    // RS232 Baud Rate
    void fnHttpServiceConfigurator::config_serial(std::string port, std::string baud, std::string command, std::string proceed)
    {
        if (!baud.empty())
        {
            //Debug_printf("Set RS232 baud: %s\n", atoi(baud.c_str()));
            Config.store_serial_baud(atoi(baud.c_str()));
            Config.save();
        }
    }
#endif // !ESP_PLATFORM

void fnHttpServiceConfigurator::config_boip(std::string enable_boip, std::string boip_host_port)
{
    Debug_printf("Set Bus Over IP: %s,%s\n", enable_boip.c_str(), boip_host_port.c_str());

    // Store our change in Config
    if (boip_host_port.empty())
    {
        Config.store_boip_host("");
        Config.store_boip_port(CONFIG_DEFAULT_BOIP_PORT);
    }
    else
    {
        std::size_t found = boip_host_port.find(':');
        std::string host = boip_host_port;
        int port = CONFIG_DEFAULT_BOIP_PORT;
        if (found != std::string::npos)
        {
            host = boip_host_port.substr(0, found);
            port = std::atoi(boip_host_port.substr(found+1).c_str());
            if (port < 1 || port > 65535)
                port = CONFIG_DEFAULT_BOIP_PORT;
        }
        Config.store_boip_host(host.c_str());
        Config.store_boip_port(port);
    }

    // Update settings (on ESP reboot is needed)
#ifndef ESP_PLATFORM
#if defined(BUILD_ATARI) || defined(BUILD_COCO)
    SYSTEM_BUS.setHost(Config.get_boip_host().c_str(), Config.get_boip_port());
#endif
#endif

    if (!enable_boip.empty())
    {
        Config.store_boip_enabled(util_string_value_is_true(enable_boip));
    }

    // Apply settings (on ESP reboot is needed)
#ifndef ESP_PLATFORM
#if defined(BUILD_ATARI) ||  defined(BUILD_COCO)
    SYSTEM_BUS.selectSerialPort(Config.get_boip_enabled() == 0);
#endif
#endif

    // Save changes
    Config.save();
}

void fnHttpServiceConfigurator::config_pclink_enabled(std::string enabled)
{
    Debug_printf("New PCLink Enable Value: %s\n", enabled.c_str());
    Config.store_pclink_enabled(atoi(enabled.c_str()));
    Config.save();
}

#ifdef ESP_PLATFORM
static void reboot_task(void *arg)
{
    fnSystem.reboot();
    vTaskDelay(1);
}
#endif

int fnHttpServiceConfigurator::process_config_post(const char *postdata, size_t postlen)
{
    Debug_printf("process_config_post: %s\n", postdata);
    // Create a new buffer for the url-decoded version of the data
    char *decoded_buf = (char *)malloc(postlen + 1);
    if (decoded_buf == nullptr)
    {
        Debug_printf("process_config_post: could not allocate %u bytes\n", (unsigned)(postlen + 1));
        return -1;
    }
    url_decode(decoded_buf, postdata, postlen);

    std::map<std::string, std::string> postvals = parse_postdata(decoded_buf, postlen);

    free(decoded_buf);

#if !defined(ESP_PLATFORM) || defined(BUILD_RS232)
    bool update_serial = false;
    std::string str_serial_port;
    std::string str_serial_baud;
    std::string str_serial_command;
    std::string str_serial_proceed;
#endif
    bool update_boip = false;
    std::string str_boip_enable;
    std::string str_boip_host;

    for (std::map<std::string, std::string>::iterator i = postvals.begin(); i != postvals.end(); ++i)
    {
        if (i->first.compare("resetfuji") == 0)
        {
        #ifdef ESP_PLATFORM
            // Start a new task to reboot or we get stuck in endless loop waiting for web service to end.
            // reboot() shuts down every device on the bus, which overflows a 2 KB stack.
            if (xTaskCreate(reboot_task, "reboot_task", 8192, nullptr, 15, nullptr) != pdPASS)
            {
                // Task creation fails exactly when memory is exhausted - the case the
                // user is trying to reset out of. Reboot immediately; esp_restart()
                // doesn't wait on the web service, so the endless-loop hazard of an
                // orderly reboot doesn't apply.
                Debug_printv("could not create reboot task, restarting immediately");
                esp_restart();
            }
        #endif
        }
        else if (i->first.compare("printermodel1") == 0)
        {
            config_printer_model(i->first, i->second);
        }
        else if (i->first.compare("printerport1") == 0)
        {
            config_printer_port(i->first, i->second);
        }
        else if (i->first.compare("hsioindex") == 0)
        {
            config_hsio(i->second);
        }
        else if (i->first.compare("timezone") == 0)
        {
            config_timezone(i->second);
        }
        else if (i->first.compare("hostname") == 0)
        {
            config_hostname(i->second);
        }
        else if (i->first.compare("netstream_mode") == 0)
        {
            config_netstream_mode(i->second);
        }
        else if (i->first.compare("netstream_register") == 0)
        {
            config_netstream_register(i->second);
        }
        else if (i->first.compare("netstream_host") == 0)
        {
            config_netstream(i->second);
        }
        else if (i->first.compare("play_record") == 0)
        {
            config_cassette_play(i->second);
        }
        else if (i->first.compare("pulldown") == 0)
        {
            config_cassette_resistor(i->second);
        }
        else if (i->first.compare("rew") == 0)
        {
            config_cassette_rewind();
        }
        else if (i->first.compare("rewind_seconds") == 0)
        {
            config_cassette_rewind_seconds(i->second);
        }
        else if (i->first.compare("cassette_enabled") == 0)
        {
            config_cassette_enabled(i->second);
        }
        else if (i->first.compare("rotation_sounds") == 0)
        {
            config_rotation_sounds(i->second);
        }
        else if (i->first.compare("config_enable") == 0)
        {
            config_enable_config(i->second);
        }
        else if (i->first.compare("status_wait_enable") == 0)
        {
            config_status_wait_enable(i->second);
        }
        else if (i->first.compare("boot_mode") == 0)
        {
            config_boot_mode(i->second);
        }
        else if (i->first.compare("printer_enabled") == 0)
        {
            config_printer_enabled(i->second);
        }
        else if (i->first.compare("ipp_enabled") == 0)
        {
            config_ipp_enabled(i->second);
        }
        else if (i->first.compare("ipp_endpoint") == 0)
        {
            config_ipp_endpoint(i->second);
        }
        else if (i->first.compare("modem_enabled") == 0)
        {
            config_modem_enabled(i->second);
        }
        else if (i->first.compare("modem_sniffer_enabled") == 0)
        {
            config_modem_sniffer_enabled(i->second);
        }
        else if (i->first.compare("modem_connect_delay_ms") == 0)
        {
            config_modem_connect_delay_ms(i->second);
        }
        else if (i->first.compare("passphrase_encrypt") == 0)
        {
            config_encrypt_passphrase_enabled(i->second);
        }
        else if (i->first.compare("apetime_enabled") == 0)
        {
            config_apetime_enabled(i->second);
        }
        else if (i->first.compare("cpm_enabled") == 0)
        {
            config_cpm_enabled(i->second);
        }
        else if (i->first.compare("cpm_ccp") == 0)
        {
            config_cpm_ccp(i->second);
        }
        else if (i->first.compare("alt_cfg") == 0)
        {
            config_alt_filename(i->second);
        }
        else if (i->first.compare("config_ng") == 0)
        {
            config_ng(i->second);
        }
#if !defined(ESP_PLATFORM) || defined(BUILD_RS232)
        else if (i->first.compare("serial_port") == 0)
        {
            str_serial_port = i->second;
            update_serial = true;
        }
        else if (i->first.compare("serial_baud") == 0)
        {
            str_serial_baud = i->second;
            update_serial = true;
        }
        else if (i->first.compare("serial_command") == 0)
        {
            str_serial_command = i->second;
            update_serial = true;
        }
        else if (i->first.compare("serial_proceed") == 0)
        {
            str_serial_proceed = i->second;
            update_serial = true;
        }
#endif
        else if (i->first.compare("boip_enable") == 0)
        {
            str_boip_enable = i->second;
            update_boip = true;
        }
        else if (i->first.compare("boip_host") == 0)
        {
            str_boip_host = i->second;
            update_boip = true;
        }
        else if (i->first.compare("pclink_enabled") == 0)
        {
            config_pclink_enabled(i->second);
        }
    } // end for loop

    if (udpactivate)
    {
        udpactivate = false;
        netstream_activate();
    }

#if !defined(ESP_PLATFORM) || defined(BUILD_RS232)
    if (update_serial)
    {
        config_serial(str_serial_port, str_serial_baud, str_serial_command, str_serial_proceed);
    }
#endif
    if (update_boip)
    {
        config_boip(str_boip_enable, str_boip_host);
    }

    return 0;
}
#include <cstdlib>
