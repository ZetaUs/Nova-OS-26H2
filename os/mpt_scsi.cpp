typedef unsigned char uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int uint32_t;
typedef unsigned long long uint64_t;
typedef unsigned long long uintptr_t;

static const uint16_t pci_config_address = 0x0CF8;
static const uint16_t pci_config_data = 0x0CFC;
static const uint32_t mpt_vendor_id = 0x1000;
static const uint32_t mpt_53c1030_device_id = 0x0030;
static const uint32_t mpt_sas1068_device_id = 0x0054;
static const uint32_t mpt_register_bytes = 0x100;

static const uint32_t mpt_doorbell = 0x00;
static const uint32_t mpt_host_interrupt_status = 0x30;
static const uint32_t mpt_host_interrupt_mask = 0x34;
static const uint32_t mpt_request_fifo = 0x40;
static const uint32_t mpt_reply_fifo = 0x44;

static const uint32_t mpt_ioc_state_mask = 0xF0000000;
static const uint32_t mpt_ioc_state_ready = 0x10000000;
static const uint32_t mpt_ioc_state_operational = 0x20000000;
static const uint32_t mpt_doorbell_active = 0x08000000;
static const uint32_t mpt_doorbell_interrupt = 0x00000001;
static const uint32_t mpt_iop_doorbell_status = 0x80000000;
static const uint32_t mpt_reply_address = 0x80000000;
static const uint32_t mpt_fifo_empty = 0xFFFFFFFF;

static const uint32_t mpt_request_offset = 0x000;
static const uint32_t mpt_reply_offset = 0x400;
static const uint32_t mpt_reply_frame_size = 128;
static const uint32_t mpt_reply_frame_count = 8;
static const uint32_t mpt_sense_offset = 0x800;
static const uint32_t mpt_sense_size = 96;
static const uint32_t mpt_data_offset = 0x1000;
static const uint32_t mpt_data_size = 0x10000;
static const uint32_t mpt_dma_size = mpt_data_offset + mpt_data_size;
static const uint32_t mpt_request_frame_minimum = 0x38;
static const uint32_t mpt_request_frame_maximum = 0x400;
static const uint32_t mpt_handshake_reply_size = 80;
static const uint32_t mpt_max_disks = 8;
static const uint32_t mpt_max_targets = 16;
static const uint32_t mpt_handshake_poll_limit = 1000000;
static const uint32_t mpt_reset_poll_limit = 5000000;
static const uint32_t mpt_port_poll_limit = 5000000;
static const uint32_t mpt_request_poll_limit = 10000000;
static const uint32_t mpt_context_port_enable = 0x1F000001;
static const uint32_t mpt_interrupt_mask_all = 0x00000009;
static const uint32_t mpt_status_success = 0x0000;
static const uint32_t mpt_status_recovered_error = 0x0040;
static const uint32_t mpt_status_data_underrun = 0x0045;
static const uint32_t mpt_scsi_state_autosense_valid = 0x01;
static const uint32_t mpt_control_write = 0x01000000;
static const uint32_t mpt_control_read = 0x02000000;
static const uint32_t mpt_sge_simple_last = 0xD1000000;
static const uint32_t mpt_sge_host_to_ioc = 0x04000000;

static volatile uint32_t* mpt_registers;
static uint32_t mpt_disk_targets[mpt_max_disks];
static uint32_t mpt_disk_sectors[mpt_max_disks];
static uint32_t mpt_disk_total;
static uint32_t mpt_request_context;
static uint32_t mpt_request_frame_dwords;
static uint32_t mpt_target_count;
static bool mpt_controller_ready;
static __attribute__((aligned(4096))) uint8_t mpt_dma_area[mpt_dma_size];

static uint8_t port_in8(uint16_t port) {
    uint8_t value;
    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static uint16_t port_in16(uint16_t port) {
    uint16_t value;
    __asm__ volatile("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static uint32_t port_in32(uint16_t port) {
    uint32_t value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void port_out8(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static void port_out16(uint16_t port, uint16_t value) {
    __asm__ volatile("outw %0, %1" : : "a"(value), "Nd"(port));
}

static void port_out32(uint16_t port, uint32_t value) {
    __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static uint32_t pci_read32(uint8_t bus, uint8_t device, uint8_t function,
                           uint8_t offset) {
    const uint32_t address = 0x80000000 |
        (static_cast<uint32_t>(bus) << 16) |
        (static_cast<uint32_t>(device) << 11) |
        (static_cast<uint32_t>(function) << 8) | (offset & 0xFC);
    port_out32(pci_config_address, address);
    return port_in32(pci_config_data);
}

static uint16_t pci_read16(uint8_t bus, uint8_t device, uint8_t function,
                           uint8_t offset) {
    const uint32_t address = 0x80000000 |
        (static_cast<uint32_t>(bus) << 16) |
        (static_cast<uint32_t>(device) << 11) |
        (static_cast<uint32_t>(function) << 8) | (offset & 0xFC);
    port_out32(pci_config_address, address);
    return port_in16(static_cast<uint16_t>(
        pci_config_data + (offset & 2)));
}

static void pci_write16(uint8_t bus, uint8_t device, uint8_t function,
                        uint8_t offset, uint16_t value) {
    const uint32_t address = 0x80000000 |
        (static_cast<uint32_t>(bus) << 16) |
        (static_cast<uint32_t>(device) << 11) |
        (static_cast<uint32_t>(function) << 8) | (offset & 0xFC);
    port_out32(pci_config_address, address);
    port_out16(static_cast<uint16_t>(pci_config_data + (offset & 2)), value);
}

static bool find_mpt_registers() {
    for (uint32_t bus = 0; bus < 256; ++bus) {
        for (uint32_t device = 0; device < 32; ++device) {
            const uint32_t function_zero =
                pci_read32(static_cast<uint8_t>(bus),
                           static_cast<uint8_t>(device), 0, 0);
            if (function_zero == 0xFFFFFFFF ||
                (function_zero & 0xFFFF) != mpt_vendor_id) continue;

            const uint32_t device_id = function_zero >> 16;
            if (device_id != mpt_53c1030_device_id &&
                device_id != mpt_sas1068_device_id) continue;

            const uint32_t header =
                pci_read32(static_cast<uint8_t>(bus),
                           static_cast<uint8_t>(device), 0, 0x0C);
            const uint32_t function_count =
                (header & 0x00800000) != 0 ? 8 : 1;
            for (uint32_t function = 0; function < function_count;
                 ++function) {
                const uint32_t id =
                    pci_read32(static_cast<uint8_t>(bus),
                               static_cast<uint8_t>(device),
                               static_cast<uint8_t>(function), 0);
                if ((id & 0xFFFF) != mpt_vendor_id ||
                    (id >> 16) != device_id) continue;

                uint64_t register_base = 0;
                for (uint32_t bar = 0; bar < 6; ++bar) {
                    const uint32_t value =
                        pci_read32(static_cast<uint8_t>(bus),
                                   static_cast<uint8_t>(device),
                                   static_cast<uint8_t>(function),
                                   static_cast<uint8_t>(0x10 + bar * 4));
                    if (value == 0 || value == 0xFFFFFFFF ||
                        (value & 1) != 0) continue;
                    const uint32_t type = (value >> 1) & 3;
                    if (type == 3) continue;
                    register_base = value & 0xFFFFFFF0;
                    if (type == 2) {
                        if (bar == 5) {
                            register_base = 0;
                            continue;
                        }
                        const uint32_t high =
                            pci_read32(static_cast<uint8_t>(bus),
                                       static_cast<uint8_t>(device),
                                       static_cast<uint8_t>(function),
                                       static_cast<uint8_t>(0x14 + bar * 4));
                        if (high != 0) {
                            register_base = 0;
                            ++bar;
                            continue;
                        }
                        ++bar;
                    }
                    if (register_base != 0) break;
                }

                if (register_base == 0 ||
                    register_base > 0xFFFFFFFFULL - mpt_register_bytes) {
                    continue;
                }

                uint16_t command = pci_read16(
                    static_cast<uint8_t>(bus), static_cast<uint8_t>(device),
                    static_cast<uint8_t>(function), 0x04);
                command = static_cast<uint16_t>(command | 0x0406);
                pci_write16(static_cast<uint8_t>(bus),
                            static_cast<uint8_t>(device),
                            static_cast<uint8_t>(function), 0x04, command);
                mpt_registers =
                    reinterpret_cast<volatile uint32_t*>(
                        static_cast<uintptr_t>(register_base));
                return true;
            }
        }
    }
    return false;
}

static uint32_t mpt_read_register(uint32_t offset) {
    return mpt_registers[offset / sizeof(uint32_t)];
}

static void mpt_write_register(uint32_t offset, uint32_t value) {
    mpt_registers[offset / sizeof(uint32_t)] = value;
}

static bool mpt_wait_register(uint32_t offset, uint32_t mask,
                              uint32_t expected, uint32_t limit) {
    for (uint32_t attempt = 0; attempt < limit; ++attempt) {
        if ((mpt_read_register(offset) & mask) == expected) return true;
        __asm__ volatile("pause");
    }
    return false;
}

static uint16_t read_le16(const uint8_t* bytes, uint32_t offset) {
    return static_cast<uint16_t>(bytes[offset]) |
           (static_cast<uint16_t>(bytes[offset + 1]) << 8);
}

static uint32_t read_le32(const uint8_t* bytes, uint32_t offset) {
    return static_cast<uint32_t>(bytes[offset]) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

static void write_le16(uint8_t* bytes, uint32_t offset, uint16_t value) {
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
}

static void write_le32(uint8_t* bytes, uint32_t offset, uint32_t value) {
    bytes[offset] = static_cast<uint8_t>(value);
    bytes[offset + 1] = static_cast<uint8_t>(value >> 8);
    bytes[offset + 2] = static_cast<uint8_t>(value >> 16);
    bytes[offset + 3] = static_cast<uint8_t>(value >> 24);
}

static bool mpt_handshake(const uint32_t* request, uint32_t request_dwords,
                          uint8_t* reply, uint32_t reply_capacity) {
    if ((mpt_read_register(mpt_doorbell) & mpt_doorbell_active) != 0 ||
        request_dwords == 0 || request_dwords > 255) return false;

    mpt_write_register(mpt_host_interrupt_status, 0);
    const uint32_t start = (0x42U << 24) | (request_dwords << 16);
    mpt_write_register(mpt_doorbell, start);
    if (!mpt_wait_register(mpt_host_interrupt_status,
                           mpt_doorbell_interrupt,
                           mpt_doorbell_interrupt,
                           mpt_handshake_poll_limit)) return false;
    mpt_write_register(mpt_host_interrupt_status, 0);
    if (!mpt_wait_register(mpt_host_interrupt_status,
                           mpt_iop_doorbell_status, 0,
                           mpt_handshake_poll_limit)) return false;

    for (uint32_t index = 0; index < request_dwords; ++index) {
        mpt_write_register(mpt_doorbell, request[index]);
        if (!mpt_wait_register(mpt_host_interrupt_status,
                               mpt_iop_doorbell_status, 0,
                               mpt_handshake_poll_limit)) return false;
    }

    uint32_t reply_words = 2;
    uint32_t word_index = 0;
    while (word_index < reply_words) {
        if (!mpt_wait_register(mpt_host_interrupt_status,
                               mpt_doorbell_interrupt,
                               mpt_doorbell_interrupt,
                               mpt_handshake_poll_limit)) return false;
        const uint16_t word =
            static_cast<uint16_t>(mpt_read_register(mpt_doorbell));
        if (word_index * 2 + 1 < reply_capacity) {
            reply[word_index * 2] = static_cast<uint8_t>(word);
            reply[word_index * 2 + 1] = static_cast<uint8_t>(word >> 8);
        }
        mpt_write_register(mpt_host_interrupt_status, 0);
        ++word_index;
        if (word_index == 2) {
            const uint32_t declared_words =
                static_cast<uint32_t>(reply[2]) * 2;
            if (declared_words < 2 ||
                declared_words * 2 > reply_capacity) return false;
            reply_words = declared_words;
        }
    }

    if (!mpt_wait_register(mpt_host_interrupt_status,
                           mpt_doorbell_interrupt,
                           mpt_doorbell_interrupt,
                           mpt_handshake_poll_limit)) return false;
    mpt_write_register(mpt_host_interrupt_status, 0);
    return true;
}

static bool mpt_make_ready() {
    if ((mpt_read_register(mpt_doorbell) & mpt_ioc_state_mask) !=
        mpt_ioc_state_ready) {
        mpt_write_register(mpt_doorbell, 0x40000000);
        if (!mpt_wait_register(mpt_doorbell, mpt_ioc_state_mask,
                               mpt_ioc_state_ready,
                               mpt_reset_poll_limit)) return false;
    }
    return true;
}

static bool mpt_start_ioc() {
    mpt_write_register(mpt_host_interrupt_mask, mpt_interrupt_mask_all);
    if (!mpt_make_ready()) return false;

    uint32_t facts_request[3] = { 0x03000000, 0, 0 };
    uint8_t facts_reply[mpt_handshake_reply_size] = {};
    if (!mpt_handshake(facts_request, 3, facts_reply,
                       sizeof(facts_reply)) ||
        facts_reply[3] != 0x03 ||
        read_le16(facts_reply, 14) != mpt_status_success) return false;

    mpt_request_frame_dwords = read_le16(facts_reply, 0x1A);
    const uint32_t request_frame_bytes = mpt_request_frame_dwords * 4;
    if (request_frame_bytes < mpt_request_frame_minimum ||
        request_frame_bytes > mpt_request_frame_maximum ||
        facts_reply[0x2F] == 0) return false;
    mpt_target_count = facts_reply[0x2E];
    if (mpt_target_count == 0 || mpt_target_count > mpt_max_targets) {
        mpt_target_count = mpt_max_targets;
    }

    uint32_t init_request[11] = {};
    uint8_t* init_bytes = reinterpret_cast<uint8_t*>(init_request);
    init_bytes[0] = 0x04;
    init_bytes[3] = 0x02;
    init_bytes[5] = static_cast<uint8_t>(mpt_target_count);
    init_bytes[6] = 1;
    write_le16(init_bytes, 12, mpt_reply_frame_size);
    write_le16(init_bytes, 40, 0x0105);
    write_le16(init_bytes, 42, 0x0E00);
    uint8_t init_reply[mpt_handshake_reply_size] = {};
    if (!mpt_handshake(init_request, 11, init_reply,
                       sizeof(init_reply)) ||
        init_reply[3] != 0x02 ||
        read_le16(init_reply, 14) != mpt_status_success ||
        (mpt_read_register(mpt_doorbell) & mpt_ioc_state_mask) !=
            mpt_ioc_state_operational) return false;

    for (uint32_t frame = 0; frame < mpt_reply_frame_count; ++frame) {
        const uint32_t address = static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(mpt_dma_area) +
            mpt_reply_offset + frame * mpt_reply_frame_size);
        mpt_write_register(mpt_reply_fifo, address);
    }

    uint8_t* request_frame = mpt_dma_area + mpt_request_offset;
    for (uint32_t byte = 0;
         byte < mpt_request_frame_dwords * 4; ++byte) {
        request_frame[byte] = 0;
    }
    request_frame[3] = 0x06;
    write_le32(request_frame, 8, mpt_context_port_enable);
    __asm__ volatile("mfence" : : : "memory");
    mpt_write_register(mpt_request_fifo, static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_request_offset));

    uint32_t response = mpt_fifo_empty;
    for (uint32_t attempt = 0; attempt < mpt_port_poll_limit; ++attempt) {
        response = mpt_read_register(mpt_reply_fifo);
        if (response != mpt_fifo_empty) break;
        __asm__ volatile("pause");
    }
    if (response == mpt_fifo_empty) return false;
    if ((response & mpt_reply_address) == 0) {
        if (response != mpt_context_port_enable) return false;
    } else {
        const uint32_t frame_address = (response & ~mpt_reply_address) << 1;
        const uint32_t first_reply = static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_reply_offset);
        if (frame_address < first_reply ||
            frame_address >= first_reply +
                mpt_reply_frame_count * mpt_reply_frame_size ||
            (frame_address - first_reply) % mpt_reply_frame_size != 0) {
            return false;
        }
        const uint32_t frame_offset =
            mpt_reply_offset + frame_address - first_reply;
        const bool succeeded =
            (read_le16(mpt_dma_area + frame_offset, 14) & 0x7FFF) ==
            mpt_status_success;
        mpt_write_register(mpt_reply_fifo, frame_address);
        if (!succeeded) return false;
    }
    return true;
}

static bool mpt_execute(uint32_t target, const uint8_t* cdb,
                        uint32_t cdb_length, uint32_t direction,
                        uint32_t data_length, uint8_t* data) {
    if (!mpt_controller_ready || target >= mpt_max_targets ||
        cdb == 0 || cdb_length == 0 || cdb_length > 16 ||
        data_length > mpt_data_size ||
        (data_length != 0 && data == 0)) return false;
    if (reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_dma_size >
        0x100000000ULL) return false;

    uint8_t* frame = mpt_dma_area + mpt_request_offset;
    for (uint32_t byte = 0;
         byte < mpt_request_frame_dwords * 4; ++byte) {
        frame[byte] = 0;
    }
    for (uint32_t byte = 0; byte < data_length; ++byte) {
        mpt_dma_area[mpt_data_offset + byte] =
            direction == mpt_control_write ? data[byte] : 0;
    }
    for (uint32_t byte = 0; byte < mpt_sense_size; ++byte) {
        mpt_dma_area[mpt_sense_offset + byte] = 0;
    }

    mpt_request_context = mpt_request_context % 0x0FFFFFFF + 1;
    frame[0] = static_cast<uint8_t>(target);
    frame[1] = 0;
    frame[3] = 0x00;
    frame[4] = static_cast<uint8_t>(cdb_length);
    frame[5] = static_cast<uint8_t>(mpt_sense_size);
    write_le32(frame, 8, mpt_request_context);
    frame[13] = 0;
    write_le32(frame, 20, direction);
    for (uint32_t byte = 0; byte < cdb_length; ++byte) {
        frame[24 + byte] = cdb[byte];
    }
    write_le32(frame, 40, data_length);
    write_le32(frame, 44, static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_sense_offset));
    if (data_length != 0) {
        uint32_t sge_flags = mpt_sge_simple_last | data_length;
        if (direction == mpt_control_write) {
            sge_flags |= mpt_sge_host_to_ioc;
        }
        write_le32(frame, 48, sge_flags);
        write_le32(frame, 52, static_cast<uint32_t>(
            reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_data_offset));
    }

    __asm__ volatile("mfence" : : : "memory");
    mpt_write_register(mpt_request_fifo, static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_request_offset));

    uint32_t response = mpt_fifo_empty;
    for (uint32_t attempt = 0; attempt < mpt_request_poll_limit; ++attempt) {
        response = mpt_read_register(mpt_reply_fifo);
        if (response != mpt_fifo_empty) break;
        __asm__ volatile("pause");
    }
    if (response == mpt_fifo_empty) {
        mpt_controller_ready = mpt_start_ioc();
        return false;
    }
    __asm__ volatile("mfence" : : : "memory");

    if ((response & mpt_reply_address) == 0) {
        if (response != mpt_request_context) return false;
        if (direction == mpt_control_read) {
            for (uint32_t byte = 0; byte < data_length; ++byte) {
                data[byte] = mpt_dma_area[mpt_data_offset + byte];
            }
        }
        return true;
    }

    const uint32_t frame_address = (response & ~mpt_reply_address) << 1;
    const uint32_t first_reply = static_cast<uint32_t>(
        reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_reply_offset);
    if (frame_address < first_reply ||
        frame_address >= first_reply +
            mpt_reply_frame_count * mpt_reply_frame_size ||
        (frame_address - first_reply) % mpt_reply_frame_size != 0) {
        return false;
    }
    const uint32_t frame_offset = mpt_reply_offset + frame_address - first_reply;
    const uint8_t* reply = mpt_dma_area + frame_offset;
    const uint32_t reply_context = read_le32(reply, 8);
    const uint16_t ioc_status = read_le16(reply, 14) & 0x7FFF;
    const uint8_t scsi_status = reply[12];
    const uint8_t scsi_state = reply[13];
    const uint32_t transfer_count = read_le32(reply, 20);
    const bool success =
        reply_context == mpt_request_context &&
        (ioc_status == mpt_status_success ||
         ioc_status == mpt_status_recovered_error ||
         ioc_status == mpt_status_data_underrun) &&
        scsi_status == 0 && transfer_count == data_length;
    mpt_write_register(mpt_reply_fifo, frame_address);
    if (!success || (scsi_state & mpt_scsi_state_autosense_valid) != 0) {
        return false;
    }
    if (direction == mpt_control_read) {
        for (uint32_t byte = 0; byte < data_length; ++byte) {
            data[byte] = mpt_dma_area[mpt_data_offset + byte];
        }
    }
    return true;
}

static bool mpt_probe_disk(uint32_t target, uint32_t& sector_count) {
    uint8_t inquiry_cdb[6] = { 0x12, 0, 0, 0, 36, 0 };
    uint8_t* const inquiry = mpt_dma_area + mpt_data_offset;
    if (!mpt_execute(target, inquiry_cdb, sizeof(inquiry_cdb),
                     mpt_control_read, 36, inquiry) ||
        (inquiry[0] & 0x1F) != 0) return false;

    uint8_t capacity_cdb[10] = { 0x25 };
    uint8_t* const capacity = mpt_dma_area + mpt_data_offset;
    if (!mpt_execute(target, capacity_cdb, sizeof(capacity_cdb),
                     mpt_control_read, 8, capacity)) return false;
    const uint32_t last_lba =
        (static_cast<uint32_t>(capacity[0]) << 24) |
        (static_cast<uint32_t>(capacity[1]) << 16) |
        (static_cast<uint32_t>(capacity[2]) << 8) |
        static_cast<uint32_t>(capacity[3]);
    const uint32_t block_size =
        (static_cast<uint32_t>(capacity[4]) << 24) |
        (static_cast<uint32_t>(capacity[5]) << 16) |
        (static_cast<uint32_t>(capacity[6]) << 8) |
        static_cast<uint32_t>(capacity[7]);
    if (last_lba == 0xFFFFFFFF || block_size != 512) return false;
    sector_count = last_lba + 1;
    return sector_count != 0;
}

extern "C" bool mpt_initialize() {
    mpt_controller_ready = false;
    mpt_disk_total = 0;
    if (!find_mpt_registers()) return false;
    if (reinterpret_cast<uintptr_t>(mpt_dma_area) + mpt_dma_size >
        0x100000000ULL) return false;
    if (!mpt_start_ioc()) return false;

    mpt_controller_ready = true;
    for (uint32_t target = 0;
         target < mpt_target_count && mpt_disk_total < mpt_max_disks;
         ++target) {
        uint32_t sectors = 0;
        if (!mpt_probe_disk(target, sectors)) continue;
        mpt_disk_targets[mpt_disk_total] = target;
        mpt_disk_sectors[mpt_disk_total] = sectors;
        ++mpt_disk_total;
    }
    return true;
}

extern "C" uint32_t mpt_disk_count() {
    return mpt_disk_total;
}

extern "C" bool mpt_read_sector(uint32_t disk, uint32_t lba,
                                  uint8_t* destination) {
    if (disk >= mpt_disk_total || lba >= mpt_disk_sectors[disk] ||
        destination == 0) return false;
    uint8_t cdb[10] = {};
    cdb[0] = 0x28;
    cdb[2] = static_cast<uint8_t>(lba >> 24);
    cdb[3] = static_cast<uint8_t>(lba >> 16);
    cdb[4] = static_cast<uint8_t>(lba >> 8);
    cdb[5] = static_cast<uint8_t>(lba);
    cdb[8] = 1;
    return mpt_execute(mpt_disk_targets[disk], cdb, sizeof(cdb),
                       mpt_control_read, 512, destination);
}

extern "C" bool mpt_write_sector(uint32_t disk, uint32_t lba,
                                   const uint8_t* source) {
    if (disk >= mpt_disk_total || lba >= mpt_disk_sectors[disk] ||
        source == 0) return false;
    uint8_t cdb[10] = {};
    cdb[0] = 0x2A;
    cdb[2] = static_cast<uint8_t>(lba >> 24);
    cdb[3] = static_cast<uint8_t>(lba >> 16);
    cdb[4] = static_cast<uint8_t>(lba >> 8);
    cdb[5] = static_cast<uint8_t>(lba);
    cdb[8] = 1;
    uint8_t write_buffer[512];
    for (uint32_t byte = 0; byte < sizeof(write_buffer); ++byte) {
        write_buffer[byte] = source[byte];
    }
    if (!mpt_execute(mpt_disk_targets[disk], cdb, sizeof(cdb),
                     mpt_control_write, 512, write_buffer)) return false;

    uint8_t flush_cdb[10] = { 0x35 };
    return mpt_execute(mpt_disk_targets[disk], flush_cdb,
                       sizeof(flush_cdb), 0, 0, 0);
}
