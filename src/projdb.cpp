#include "projdb.hpp"

#include <cstdint>
#include <fstream>
#include <vector>

namespace gdalwhy {

namespace {

using Bytes = std::vector<unsigned char>;

struct Value {
    std::string text;
    std::int64_t integer = 0;
};

class Database {
public:
    explicit Database(const std::filesystem::path& file) : stream_(file, std::ios::binary) {
        Bytes header(100);
        if (!stream_.read(reinterpret_cast<char*>(header.data()), header.size())) {
            return;
        }
        if (std::string(header.begin(), header.begin() + 15) != "SQLite format 3") {
            return;
        }
        pageSize_ = (header[16] << 8) | header[17];
        if (pageSize_ == 1) {
            pageSize_ = 65536;
        }
        usable_ = pageSize_ - header[20];
    }

    bool valid() const { return pageSize_ >= 512 && usable_ >= 480; }

    // Calls visit with the columns of every record in the b-tree rooted at page number.
    // Records that spill onto overflow pages are skipped: the rows read here are short.
    template <typename Visitor>
    void walk(std::uint32_t number, Visitor&& visit, int depth = 0) {
        if (depth > 20) {
            return;
        }
        Bytes page = read(number);
        if (page.empty()) {
            return;
        }
        const std::size_t base = number == 1 ? 100 : 0;
        const int type = page[base];
        const bool interior = type == 0x02 || type == 0x05;
        const bool index = type == 0x02 || type == 0x0a;
        if (!interior && !index && type != 0x0d) {
            return;
        }
        const std::size_t cells = (page[base + 3] << 8) | page[base + 4];
        const std::size_t pointers = base + (interior ? 12 : 8);

        for (std::size_t i = 0; i < cells && pointers + 2 * i + 1 < page.size(); ++i) {
            std::size_t offset = (page[pointers + 2 * i] << 8) | page[pointers + 2 * i + 1];
            if (interior) {
                walk(bigEndian(page, offset, 4), visit, depth + 1);
                offset += 4;
            }
            if (type == 0x05) {
                continue;
            }
            std::uint64_t length = varint(page, offset);
            if (!index) {
                varint(page, offset);
            }
            const std::uint64_t maxLocal =
                index ? (usable_ - 12) * 64 / 255 - 23 : usable_ - 35;
            if (length > maxLocal || offset + length > page.size()) {
                continue;
            }
            visit(record(page, offset, offset + length));
        }
        if (interior) {
            walk(bigEndian(page, base + 8, 4), visit, depth + 1);
        }
    }

private:
    Bytes read(std::uint32_t number) {
        if (number == 0) {
            return {};
        }
        Bytes page(pageSize_);
        stream_.clear();
        stream_.seekg(static_cast<std::streamoff>(number - 1) * pageSize_);
        if (!stream_.read(reinterpret_cast<char*>(page.data()), page.size())) {
            return {};
        }
        return page;
    }

    static std::uint32_t bigEndian(const Bytes& data, std::size_t offset, int width) {
        std::uint32_t value = 0;
        for (int i = 0; i < width && offset + i < data.size(); ++i) {
            value = (value << 8) | data[offset + i];
        }
        return value;
    }

    static std::uint64_t varint(const Bytes& data, std::size_t& offset) {
        std::uint64_t value = 0;
        for (int i = 0; i < 9 && offset < data.size(); ++i) {
            const unsigned char byte = data[offset++];
            if (i == 8) {
                return (value << 8) | byte;
            }
            value = (value << 7) | (byte & 0x7f);
            if ((byte & 0x80) == 0) {
                break;
            }
        }
        return value;
    }

    static std::vector<Value> record(const Bytes& data, std::size_t start, std::size_t end) {
        std::size_t header = start;
        const std::size_t body = start + varint(data, header);
        std::size_t cursor = body;
        std::vector<Value> values;
        while (header < body && header < end) {
            const std::uint64_t type = varint(data, header);
            std::size_t size = 0;
            if (type >= 12) {
                size = (type - 12) / 2;
            } else if (type >= 1 && type <= 4) {
                size = type;
            } else if (type == 5) {
                size = 6;
            } else if (type == 6 || type == 7) {
                size = 8;
            }
            if (cursor + size > end) {
                break;
            }
            Value value;
            if (type >= 13 && type % 2 == 1) {
                value.text.assign(data.begin() + cursor, data.begin() + cursor + size);
            } else if (type >= 1 && type <= 6) {
                for (std::size_t i = 0; i < size; ++i) {
                    value.integer = (value.integer << 8) | data[cursor + i];
                }
            } else if (type == 9) {
                value.integer = 1;
            }
            values.push_back(value);
            cursor += size;
        }
        return values;
    }

    std::ifstream stream_;
    std::uint32_t pageSize_ = 0;
    std::uint32_t usable_ = 0;
};

int toInt(const std::string& text) {
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9' || value > 100000) {
            break;
        }
        value = value * 10 + (c - '0');
    }
    return value;
}

}

std::optional<ProjDatabase> readProjDatabase(const std::filesystem::path& file) {
    Database database(file);
    if (!database.valid()) {
        return std::nullopt;
    }

    std::uint32_t root = 0;
    database.walk(1, [&](const std::vector<Value>& row) {
        if (row.size() >= 4 && row[0].text == "table" && row[1].text == "metadata") {
            root = static_cast<std::uint32_t>(row[3].integer);
        }
    });
    if (root == 0) {
        return std::nullopt;
    }

    std::map<std::string, std::string> metadata;
    database.walk(root, [&](const std::vector<Value>& row) {
        if (row.size() >= 2) {
            metadata[row[0].text] = row[1].text;
        }
    });

    ProjDatabase result;
    result.layoutMajor = toInt(metadata["DATABASE.LAYOUT.VERSION.MAJOR"]);
    result.layoutMinor = toInt(metadata["DATABASE.LAYOUT.VERSION.MINOR"]);
    result.projVersion = metadata["PROJ.VERSION"];
    if (result.layoutMajor == 0) {
        return std::nullopt;
    }
    return result;
}

}
