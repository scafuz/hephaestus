#include "json_limits.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace hep::control::detail {
namespace {

using json = nlohmann::json;

// SAX handler that only counts: aborts (returns false) past a limit.
class ShapeCounter final : public nlohmann::json_sax<json> {
public:
    explicit ShapeCounter(const JsonLimits& l) : limits_(l) {}

    bool null() override { return value(); }
    bool boolean(bool) override { return value(); }
    bool number_integer(number_integer_t) override { return value(); }
    bool number_unsigned(number_unsigned_t) override { return value(); }
    bool number_float(number_float_t, const string_t&) override { return value(); }
    bool string(string_t&) override { return value(); }
    bool binary(binary_t&) override { return value(); }
    bool start_object(std::size_t) override { return open(); }
    bool key(string_t&) override { return true; }
    bool end_object() override { return close(); }
    bool start_array(std::size_t) override { return open(); }
    bool end_array() override { return close(); }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override { return false; }

private:
    bool value() { return ++values_ <= limits_.maxValues; }
    bool open() { return value() && ++depth_ <= limits_.maxDepth; }
    bool close() {
        --depth_;
        return true;
    }

    JsonLimits limits_;
    std::size_t values_ = 0;
    std::size_t depth_ = 0;
};

} // namespace

bool jsonShapeWithin(std::string_view text, const JsonLimits& limits) {
    ShapeCounter counter(limits);
    return json::sax_parse(text, &counter, json::input_format_t::json, true, false);
}

} // namespace hep::control::detail
