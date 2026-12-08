#ifdef ESP_PLATFORM
  #include <esp_system.h>
  #include <esp_heap_caps.h>
  #include <esp_rom_sys.h>
  #include <nvs_flash.h>
  #ifdef FN_TTGO16_OTA
    #include <driver/uart.h>
    #include <esp_log.h>
    #include <esp_ota_ops.h>
    #include <sdkconfig.h>
    #ifndef CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
      #error The 16 MB T-Display OTA build requires ESP-IDF app rollback
    #endif
  #endif
  #ifdef ATARI
    #include <esp32/himem.h>
  #endif
#else
  // !ESP_PLATFORM
  #include <signal.h>
  #include <unistd.h>
#endif

#include "fujiDeviceID.h"
#include "debug.h"
#include "bus.h"
#include "device.h"
#ifdef ESP_PLATFORM
  #include "keys.h"
#endif
#include "led.h"
#include "crypt.h"

#include "fnSystem.h"
#include "fnConfig.h"
#include "fnPassword.h"

#ifdef CONFIG_USB_PICOBOOT_HOST_ENABLED
#include "fnPicoUpdater.h"
#endif
#include "fnWiFi.h"

#include "fsFlash.h"
#include "clipboardManager.h"
#include "fnFsSD.h"

#include "fnLedStrip.h"

#include "httpService.h"

#ifdef ENABLE_CONSOLE
#include "../lib/console/ESP32Console.h"
using namespace ESP32Console;
Console console;
#endif

#ifdef ENABLE_DISPLAY
#include "display.h"
#endif

#ifndef ESP_PLATFORM
#include "fnTaskManager.h"
#include "version.h"
#include "build_version.h"
#endif

#ifdef BLUETOOTH_SUPPORT
#include "fnBluetooth.h"
#endif

// fnSystem is declared and defined in fnSystem.h/cpp
// fnBtManager is declared and defined in fnBluetooth.h/cpp
// fnLedManager is declared and defined in led.h/cpp
// fnKeyManager is declared and defined in keys.h/cpp
// fnHTTPD is declared and defineid in HttpService.h/cpp

systemBus SYSTEM_BUS; // Global SYSTEM_BUS object

#ifndef ESP_PLATFORM

void print_version()
{
    printf("FujiNet-PC " FN_VERSION_FULL_GIT "\n");
    printf("Version date: " FN_BUILD_GIT_DATE "\n");

    printf("Build: ");
#if defined(_WIN32)
    printf("Windows");
#elif defined(__linux__)
    printf("Linux");
#elif defined(__APPLE__)
    printf("macOS");
#else
    printf("unknown");
#endif
    printf("\n");

    printf("Target: %s\n", fnSystem.get_target_platform_str());
}

volatile int exit_for_restart = 0;

void sighandler(int signum)
{
#if !defined(_WIN32)
    if (signum == SIGHUP)
        exit_for_restart = 1;       // graceful shutdown (with restart by run-fujinet script)
    if (signum == SIGUSR1)
        _exit(EXIT_AND_RESTART);    // forced exit (with restart by run-fujinet script)
#endif
    if (fnSystem.request_for_shutdown() >= 3)
        _exit(EXIT_FAILURE);        // emergency exit after any 3 signals
}

#endif // !ESP_PLATFORM

void main_shutdown_handler()
{
    Debug_println("Shutdown handler called");
    // Give devices an opportunity to clean up before rebooting

    SYSTEM_BUS.shutdown();
}

#if defined(ESP_PLATFORM) && defined(FN_TTGO16_OTA)
static void confirm_ota_boot()
{
    constexpr char tag[] = "ttgo_ota";
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running == nullptr)
    {
        ESP_LOGE(tag, "Could not identify the running partition");
        return;
    }

    esp_ota_img_states_t state;
    const esp_err_t state_result = esp_ota_get_state_partition(running, &state);
    if (state_result != ESP_OK)
    {
        if (state_result != ESP_ERR_NOT_FOUND)
            ESP_LOGE(tag, "Could not read boot state: %s", esp_err_to_name(state_result));
        return;
    }
    if (state != ESP_OTA_IMG_PENDING_VERIFY)
        return;

    if (!fsFlash.running() || !uart_is_driver_installed(PIN_BUS_UART))
    {
        ESP_LOGW(tag, "Startup health check failed, rolling back");
        const esp_err_t rollback_result = esp_ota_mark_app_invalid_rollback_and_reboot();
        ESP_LOGE(tag, "Could not roll back: %s", esp_err_to_name(rollback_result));
        return;
    }

    const esp_err_t confirm_result = esp_ota_mark_app_valid_cancel_rollback();
    if (confirm_result == ESP_OK)
        ESP_LOGI(tag, "Update confirmed");
    else
        ESP_LOGE(tag, "Could not confirm update: %s", esp_err_to_name(confirm_result));
}
#endif

#if defined(ESP_PLATFORM) && defined(DEBUG)
// Names an OOM at the point it happens; internal-DRAM exhaustion otherwise surfaces
// far away as a timeout or a silently degraded service. esp_rom_printf because the
// allocator calls this, possibly from an ISR - Debug_printv would allocate.
static void heap_alloc_failed_hook(size_t size, uint32_t caps, const char *function_name)
{
    esp_rom_printf("ALLOC FAILED: %u bytes caps 0x%x in %s, free internal/total heap: %u/%u\r\n",
                   (unsigned)size, (unsigned)caps, function_name ? function_name : "?",
                   (unsigned)esp_get_free_internal_heap_size(), (unsigned)esp_get_free_heap_size());
}
#endif

// Initial setup
#ifdef ESP_PLATFORM
void main_setup()
#else
void main_setup(int argc, char *argv[])
#endif
{
    // Before anything reaches the Fuji device through the bus
    static PlatformFuji platformFuji;
    SYSTEM_BUS.setFuji(&platformFuji);
    // A bus that was shut down latches this. A host that restarts the service in
    // one process runs main_setup() again; TNFS would otherwise fake success.
    SYSTEM_BUS.setShuttingDown(false);

    // program arguments
#ifndef ESP_PLATFORM
    int opt;
    while ((opt = getopt(argc, argv, "Vu:c:s:")) != -1) {
        switch (opt) {
            case 'V':
                print_version();
                exit(EXIT_SUCCESS);
            case 'u':
                Config.store_general_interface_url(optarg);
                break;
            case 'c':
                Config.store_general_config_path(optarg);
                break;
            case 's':
                Config.store_general_SD_path(optarg);
                break;
            default: /* '?' */
                fprintf(stderr, "Usage: %s [-V] [-u URL] [-c config_file] [-s SD_directory]\n", argv[0]);
                exit(EXIT_FAILURE);
        }
    }
#endif

    // Startup messages
#ifdef ESP_PLATFORM

    unsigned long startms = fnSystem.millis();

#ifdef ENABLE_CONSOLE
    //You can change the console prompt before calling begin(). By default it is "ESP32>"
    console.setPrompt("fujinet[%pwd%]# ");

    //You can change the baud rate and pin numbers similar to Serial.begin() here.
    console.begin(DEBUG_SPEED);
#else
    fnDebugConsole.begin(ChannelConfig().baud(DEBUG_SPEED).deviceID(FN_UART_DEBUG));
#endif

#ifdef DEBUG
    Debug_printf("\r\n\r\n--~--~--~--\nFujiNet %s Started @ %lu\r\n", fnSystem.get_fujinet_version(), startms);
    Debug_printf("Starting heap: %lu\r\n", fnSystem.get_free_heap_size());
    Debug_printv("Heap: %lu\r\n",esp_get_free_internal_heap_size());
    heap_caps_register_failed_alloc_callback(heap_alloc_failed_hook);
    #ifdef ATARI
    Debug_printf("PsramSize %u\r\n", fnSystem.get_psram_size());
    Debug_printf("himem phys %u\r\n", esp_himem_get_phys_size());
    Debug_printf("himem free %u\r\n", esp_himem_get_free_size());
    Debug_printf("himem reserved %u\r\n", esp_himem_reserved_area_size());
    #endif // ATARI
  #endif // DEBUG
#else
// !ESP_PLATFORM
    unsigned long startms = fnSystem.millis();
    Debug_print("\n");
    Debug_print("\n");
    Debug_print("--~--~--~--\n");
    Debug_printf("FujiNet %s Started @ %lu\n", fnSystem.get_fujinet_version(), startms);
#endif

    // Install shutdown handler
#ifdef ESP_PLATFORM
    esp_register_shutdown_handler(main_shutdown_handler);

    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        Debug_println("Erasing flash");
        ESP_ERROR_CHECK(nvs_flash_erase());
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);

    // Enable GPIO Interrupt Service Routine
    gpio_install_isr_service(ESP_INTR_FLAG_DEFAULT);
#else
// !ESP_PLATFORM
    atexit(main_shutdown_handler);
    signal(SIGINT, sighandler);
    signal(SIGTERM, sighandler);
  #if defined(_WIN32)
    signal(SIGBREAK, sighandler);
  #else
    signal(SIGHUP, sighandler);
    signal(SIGUSR1, sighandler);
  #endif

  #if defined(_WIN32)
    // Initialize Winsock
    WSADATA wsaData;
    int result = WSAStartup(MAKEWORD(2,2), &wsaData);
    if (result != 0)
    {
        Debug_printf("WSAStartup failed: %d\n", result);
        exit(EXIT_FAILURE);
    }
  #endif
#endif

    fnSystem.check_hardware_ver(); // Run early to determine correct FujiNet hardware
    Debug_printf("Detected Hardware Version: %s\r\n", fnSystem.get_hardware_ver_str());

#ifdef ESP_PLATFORM
    fnKeyManager.setup();
    fnLedStrip.setup();
#endif
    fnLedManager.setup();

    fsFlash.start();
    fnClipboard.attach_storage(&fsFlash);
#ifdef ESP_PLATFORM
    fnSDFAT.start();
#else
    fnSDFAT.start(Config.get_general_SD_path().c_str());
#endif

    // setup crypto key - must be done before loading the config
    crypto.setkey("FNK" + fnWiFi.get_mac_str());

    // Load our stored configuration
    Config.load();

    // Load the device password (kept in flash, separate from the config file)
    fnPassword.setup();

#ifdef CONFIG_USB_PICOBOOT_HOST_ENABLED
    fnPicoUpdater.bootCheck();
#endif

    // WiFi/BT auto connect moved to app_main()

#ifdef BUILD_ATARI
    SYSTEM_BUS.theFuji->setup();
    SYSTEM_BUS.addDevice(SYSTEM_BUS.theFuji, FUJI_DEVICEID::FUJINET); // the FUJINET!

    if (Config.get_apetime_enabled() == true)
        SYSTEM_BUS.addDevice(&platformClock, FUJI_DEVICEID::CLOCK); // APETime compatible, extended for additional return types

    // add PCLink device only if we have SD card
    if (fnSDFAT.running())
    {
#ifdef ESP_PLATFORM
        // TODO how to get the folder SD is mounted on?
        pcLink.mount(1, "/sd"); // mount SD card as PCL1:
#else
        pcLink.mount(1, Config.get_general_SD_path().c_str()); // mount SD as PCL1:
#endif
        SYSTEM_BUS.addDevice(&pcLink, FUJI_DEVICEID::PCLINK); // PCLink
    }

    // Create a new printer object, setting its output depending on whether we have SD or not
    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;
    sioPrinter::printer_type ptype = Config.get_printer_type(0);
    if (ptype == sioPrinter::printer_type::PRINTER_INVALID)
        ptype = sioPrinter::printer_type::PRINTER_FILE_TRIM;

    Debug_printf("Creating a default printer using %s storage and type %d\r\n", ptrfs->typestring(), ptype);

    sioPrinter *ptr = new sioPrinter(ptrfs, ptype);
    fnPrinters.set_entry(0, ptr, ptype, Config.get_printer_port(0));

    SYSTEM_BUS.addDevice(ptr, (fujiDeviceID_t) (FUJI_DEVICEID::PRINTER
                                                + fnPrinters.get_port(0))); // P:

    sioR = new modem(ptrfs, Config.get_modem_sniffer_enabled()); // Config/User selected sniffer enable

    SYSTEM_BUS.addDevice(sioR, FUJI_DEVICEID::SERIAL); // R:

    SYSTEM_BUS.addDevice(&sioV, FUJI_DEVICEID::VOICE); // P3:

    // Go setup SIO
    SYSTEM_BUS.setup();
#endif // BUILD_ATARI

#ifdef BUILD_COCO
    SYSTEM_BUS.theFuji->setup();

    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;
    drivewirePrinter::printer_type ptype = Config.get_printer_type(0);
    if (ptype == drivewirePrinter::printer_type::PRINTER_INVALID)
        ptype = drivewirePrinter::printer_type::PRINTER_FILE_TRIM;

    Debug_printf("Creating a default printer using %s storage and type %d\r\n", ptrfs->typestring(), ptype);

    drivewirePrinter *ptr = new drivewirePrinter(ptrfs, ptype);
    fnPrinters.set_entry(0, ptr, ptype, Config.get_printer_port(0));
    SYSTEM_BUS.setPrinter(ptr);

    SYSTEM_BUS.setup();
#endif

#ifdef BUILD_IEC

    // Setup IEC Bus
    SYSTEM_BUS.setup();

    SYSTEM_BUS.theFuji->setup();
    //sioR = new iecModem(ptrfs, Config.get_modem_sniffer_enabled());

#endif // BUILD_IEC

#ifdef BUILD_LYNX
    SYSTEM_BUS.theFuji->setup();
    SYSTEM_BUS.setup();
#endif

#ifdef BUILD_RS232
    SYSTEM_BUS.theFuji->setup();
    SYSTEM_BUS.setup();
    SYSTEM_BUS.addDevice(SYSTEM_BUS.theFuji, FUJI_DEVICEID::FUJINET);
    SYSTEM_BUS.addDevice(&platformClock, FUJI_DEVICEID::CLOCK); // APETime compatible, extended for additional return types

    // Create a new printer object, setting its output depending on whether we have SD or not
    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;
    rs232Printer::printer_type ptype = Config.get_printer_type(0);
    if (ptype == rs232Printer::printer_type::PRINTER_INVALID)
        ptype = rs232Printer::printer_type::PRINTER_FILE_TRIM;

    Debug_printf("Creating a default printer using %s storage and type %d\r\n", ptrfs->typestring(), ptype);

    rs232Printer *ptr = new rs232Printer(ptrfs, ptype);
    fnPrinters.set_entry(0, ptr, ptype, 0);
    SYSTEM_BUS.addDevice(ptr, FUJI_DEVICEID::PRINTER); // P:

    rs232Modem *mdm = new rs232Modem(ptrfs, Config.get_modem_sniffer_enabled()); // Config/User selected sniffer enable
    SYSTEM_BUS.addDevice(mdm, FUJI_DEVICEID::SERIAL); // R:
#endif

#ifdef BUILD_RC2014
    theFuji->setup();
    SYSTEM_BUS.setup();

    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;
    rc2014Printer::printer_type ptype = Config.get_printer_type(0);
    if (ptype == rc2014Printer::printer_type::PRINTER_INVALID)
        ptype = rc2014Printer::printer_type::PRINTER_FILE_TRIM;

    Debug_printf("Creating a default printer using %s storage and type %d\r\n", ptrfs->typestring(), ptype);

    rc2014Printer *ptr = new rc2014Printer(ptrfs, ptype);
    fnPrinters.set_entry(0, ptr, ptype, Config.get_printer_port(0));

    SYSTEM_BUS.addDevice(ptr, (fujiDeviceID_t)(FUJI_DEVICEID::PRINTER + fnPrinters.get_port(0))); // P:

    sioR = new rc2014Modem(ptrfs, Config.get_modem_sniffer_enabled()); // Config/User selected sniffer enable
    SYSTEM_BUS.addDevice(sioR, FUJI_DEVICEID::SERIAL); // R:

#endif

#ifdef BUILD_ADAM
    SYSTEM_BUS.theFuji->setup();
    SYSTEM_BUS.setup();
    fnSDFAT.create_path("/FujiNet");

    Debug_printf("Adding virtual printer\r\n");
    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;
    adamPrinter::printer_type printer = Config.get_printer_type(0);
    adamPrinter *ptr = new adamPrinter(ptrfs, printer);
    fnPrinters.set_entry(0, ptr, printer, 0);
    SYSTEM_BUS.addDevice(ptr, FUJI_DEVICEID::PRINTER);
    SYSTEM_BUS.setDeviceEnabled(FUJI_DEVICEID::PRINTER, Config.get_printer_enabled());
    SYSTEM_BUS.addDevice(&platformClock, FUJI_DEVICEID::CLOCK); // APETime compatible, extended for additional return types

#ifdef VIRTUAL_ADAM_DEVICES
    Debug_printf("Physical Device Scanning...\r\n");
    sioQ = new adamQueryDevice();

#ifndef NO_VIRTUAL_KEYBOARD
    exists = sioQ->adamDeviceExists(FUJI_DEVICEID::KEYBOARD);
    if (!exists)
    {
        Debug_printf("Adding virtual keyboard\r\n");
        sioK = new adamKeyboard();
        SYSTEM_BUS.addDevice(sioK, FUJI_DEVICEID::KEYBOARD);
    }
    else
        Debug_printf("Physical keyboard found\r\n");
#endif // NO_VIRTUAL_KEYBOARD

#endif // VIRTUAL_ADAM_DEVICES

#endif // BUILD_ADAM

#ifdef BUILD_APPLE

    iwmModem *sioR;
    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;
    sioR = new iwmModem(ptrfs, Config.get_modem_sniffer_enabled());
    SYSTEM_BUS.addDevice(sioR, FUJI_DEVICEID::SERIAL);
    iwmPrinter::printer_type ptype = Config.get_printer_type(0);
    iwmPrinter *ptr = new iwmPrinter(ptrfs, ptype);
    fnPrinters.set_entry(0, ptr, ptype, Config.get_printer_port(0));
    SYSTEM_BUS.addDevice(ptr, FUJI_DEVICEID::PRINTER);

    SYSTEM_BUS.theFuji->setup();
    SYSTEM_BUS.setup(); // save device unit SP address somewhere and restore it after reboot?

#endif /* BUILD_APPLE */

#ifdef BUILD_MAC
    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;

    sioR = new macModem(ptrfs, Config.get_modem_sniffer_enabled());
    SYSTEM_BUS.setup();
    SYSTEM_BUS.theFuji->setup();

#endif // BUILD_MAC

#ifdef BUILD_CX16
    theFuji->setup();
    SYSTEM_BUS.addDevice(theFuji, CX16_DEVICEID_FUJINET); // the FUJINET!

    // Create a new printer object, setting its output depending on whether we have SD or not
    FileSystem *ptrfs = fnSDFAT.running() ? (FileSystem *)&fnSDFAT : (FileSystem *)&fsFlash;
    cx16Printer::printer_type ptype = Config.get_printer_type(0);
    if (ptype == cx16Printer::printer_type::PRINTER_INVALID)
        ptype = cx16Printer::printer_type::PRINTER_FILE_TRIM;

    Debug_printf("Creating a default printer using %s storage and type %d\r\n", ptrfs->typestring(), ptype);

    cx16Printer *ptr = new cx16Printer(ptrfs, ptype);
    fnPrinters.set_entry(0, ptr, ptype, Config.get_printer_port(0));

    SYSTEM_BUS.addDevice(ptr, CX16_DEVICEID_PRINTER + fnPrinters.get_port(0)); // P:

    // Go setup SIO
    SYSTEM_BUS.setup();
#endif

#ifdef ESP_PLATFORM
  #ifdef DEBUG
    unsigned long endms = fnSystem.millis();
    Debug_printf("\r\nAvailable heap: %lu\r\nSetup complete @ %lu (%lums)\r\n", fnSystem.get_free_heap_size(), endms, endms - startms);
    Debug_printv("Low Heap: %lu",esp_get_free_internal_heap_size());
  #endif // DEBUG

#ifdef ENABLE_DISPLAY
    DISPLAY.start();
#endif

#ifdef ENABLE_CONSOLE
    //Register builtin commands like 'reboot', 'version', or 'meminfo'
    console.registerSystemCommands();

    //Register network commands
    console.registerNetworkCommands();

    //Register the VFS specific commands
    console.registerVFSCommands();

    //Register GPIO commands
    console.registerGPIOCommands();

    //Register XFER commands
    console.registerXFERCommands();
#endif

#else
// !ESP_PLATFORM
    unsigned long endms = fnSystem.millis();
    Debug_printf("Setup complete @ %lu (%lums)\n", endms, endms - startms);
#endif
}

#ifdef BUILD_S100

// theFuji->setup();
// SYSTEM_BUS.setup();

#endif /* BUILD_S100*/

// Main high-priority service loop
void fn_service_loop(void *param)
{
#ifdef ESP_PLATFORM
    main_setup();
#else
    if (fnSystem.check_for_shutdown()) {
      return; // get out, shutdown already requested
    }
#endif

    // Now that our main service is running, try connecting to WiFi or BlueTooth
    if (Config.get_bt_status())
    {
#ifdef BLUETOOTH_SUPPORT
        // Start SIO2BT mode if we were in it last shutdown
        fnLedManager.set(eLed::LED_BT, true); // BT LED ON
        fnBtManager.start();
#endif
    }
    else if (Config.get_wifi_enabled())
    {
        // Set up the WiFi adapter if enabled in config
        fnWiFi.start();
        // Go ahead and try reconnecting to WiFi
        fnWiFi.connect();
    }

    // If we don't have config enabled, and no alternate config disk
    // selected, then just mount what we have so we are after all of
    // the setup and wifi has been started.
    //
    if (!Config.get_general_config_enabled() && Config.get_config_filename().empty())
        SYSTEM_BUS.theFuji->fujicore_mount_all_at_startup();

#ifdef BUILD_ADAM
    // All devices registered and disks mounted: hand the AdamNet bus to its own
    // high-priority core-1 task so it services the one-wire bus continuously and
    // can't be stalled by WiFi/scheduler latency mid-handshake (the desync that
    // caused intermittent "Drive Error" under PIP *.*[V]). Must be after the mount
    // above so the task never races device registration / direct-UART setup probes.
    SYSTEM_BUS.start_bus_task();
#if defined(ESP_PLATFORM) && defined(FN_TTGO16_OTA)
    confirm_ota_boot();
#endif
#endif

    // Main service loop
#ifdef ESP_PLATFORM
    // We don't have any delays in this loop, so IDLE threads will be starved
    // Shouldn't be a problem, but something to keep in mind...
    while (true)
#else
    while (fnSystem.check_for_shutdown() == 0)
#endif
    {

        // Go service BT if it's active
#ifdef BLUETOOTH_SUPPORT
        if (fnBtManager.isActive())
            fnBtManager.service();
        else
#endif // BLUETOOTH_SUPPORT

#ifdef LEAK_DEBUG
  #ifdef ESP_PLATFORM
        Debug_printv("Low Heap: %lu",esp_get_free_internal_heap_size());
  #endif
#endif
#if !(defined(BUILD_ADAM) && defined(ESP_PLATFORM))
        // ESP ADAM services the bus in its own core-1 task; every other build
        // (including ADAM PC) services it here from the main loop.
        SYSTEM_BUS.service();
#endif

#if defined(ESP_PLATFORM) && defined(DEBUG)
        // Internal DRAM checked every 10s and printed only when it changes: falling free
        // is a leak, flat free with a decaying largest block is fragmentation. The loop
        // has no delay, so anything per-iteration is unreadable at bus rates. IntMin is the
        // lowest internal free since boot, so it catches a dip between two samples.
        {
            static unsigned long last_heap_report = 0;
            static uint32_t last_low = 0, last_total = 0, last_min = 0;
            static unsigned last_blk = 0;
            unsigned long now = fnSystem.millis();
            if (now - last_heap_report >= 10000)
            {
                last_heap_report = now;
                uint32_t low = esp_get_free_internal_heap_size();
                uint32_t total = esp_get_free_heap_size();
                unsigned blk = (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
                uint32_t low_min = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
                if (low != last_low || total != last_total || blk != last_blk
                    || low_min != last_min)
                {
                    last_low = low;
                    last_total = total;
                    last_blk = blk;
                    last_min = low_min;
                    Debug_printv("Low Heap: %lu Heap: %lu MaxIntBlk: %u IntMin: %lu",
                                 low, total, blk, low_min);
                }
            }
        }
#endif

        fnClipboard.service();

#ifdef ESP_PLATFORM
        taskYIELD(); // Allow other tasks to run
#else
// !ESP_PLATFORM
        fnHTTPD.service();

        taskMgr.service();

        if (fnSystem.check_deferred_reboot())
        {
            // stop the web server first
            // web server is tested by script in restart.html to check if the program is running again
            fnHTTPD.stop();
            // exit the program with special exit code (75)
            // indicate to the controlling script (run-fujinet) that this program (fujinet) should be started again
            fnSystem.reboot(); // calls exit(75)
        }
#endif
    }
}


#ifdef ESP_PLATFORM
/*
 * This is the start/entry point for an ESP-IDF program (must use "C" linkage)
 */
extern "C"
{
    void app_main()
    {
        // cppcheck-suppress "unusedFunction"
        // Call our setup routine
        //main_setup();

// Create a new high-priority task to handle the main loop
// This is assigned to CPU1; the WiFi task ends up on CPU0
#define MAIN_STACKSIZE 32768
#ifdef BUILD_ADAM
#define MAIN_PRIORITY 17
#else
#define MAIN_PRIORITY 17
#endif
#define MAIN_CPUAFFINITY 1

        // Without this task there is no bus service at all; app_main deletes itself
        // next, so a silent failure here would leave a booted-looking brick.
        if (xTaskCreatePinnedToCore(fn_service_loop, "fnLoop",
                                    MAIN_STACKSIZE, nullptr, MAIN_PRIORITY, nullptr, MAIN_CPUAFFINITY) != pdPASS)
        {
            Debug_printv("could not create fnLoop task (%u byte stack), free internal/total heap: %lu/%lu",
                         MAIN_STACKSIZE, esp_get_free_internal_heap_size(), esp_get_free_heap_size());
            abort();
        }

        // Delete app_main() task since we no longer need it
        vTaskDelete(NULL);
    }
}

#else
// !ESP_PLATFORM

int main(int argc, char *argv[])
{
    // Call our setup routine
    main_setup(argc, argv);
    // Enter service loop
    fn_service_loop(nullptr);

    if (exit_for_restart)
        fnSystem.reboot(); // calls exit(75)
    return EXIT_SUCCESS;
}

#endif
