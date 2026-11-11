// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
//
// Ported from exteraGram
#include "ayu/utils/metadata_parsers.h"

#include "base/flat_map.h"
#include "base/zlib_help.h"
#include "lang/lang_keys.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>

namespace AyuMetadata {
namespace {

constexpr auto kMaxScan = int64(256 * 1024);
constexpr auto kMaxZipEntry = 256 * 1024;
constexpr auto kMaxZipEntries = 4096;
constexpr auto kMaxZipReads = 4;
constexpr auto kMaxZipWork = int64(1024 * 1024);
constexpr auto kMaxMp4Boxes = 4096;
constexpr auto kMaxDescription = 8000;

constexpr auto kLumaZigzag = std::array<int, 64>{
	16, 11, 12, 14, 12, 10, 16, 14, 13, 14, 18, 17, 16, 19, 24, 40,
	26, 24, 22, 22, 24, 49, 35, 37, 29, 40, 58, 51, 61, 60, 57, 51,
	56, 55, 64, 72, 92, 78, 64, 68, 87, 69, 55, 56, 80, 109, 81, 87,
	95, 98, 103, 104, 103, 62, 77, 113, 121, 112, 100, 120, 92, 101, 103, 99,
};

using Fields = QMap<QString, QString>;

struct Bytes {
	const QByteArray &data;

	[[nodiscard]] bool has(int64 at, int64 size) const {
		return (at >= 0) && (size >= 0) && (at + size <= data.size());
	}
	[[nodiscard]] uint32 u8(int64 at) const {
		return has(at, 1) ? uchar(data[at]) : 0;
	}
	[[nodiscard]] uint32 u16(int64 at, bool le = false) const {
		return le
			? (u8(at) | (u8(at + 1) << 8))
			: ((u8(at) << 8) | u8(at + 1));
	}
	[[nodiscard]] uint32 u32(int64 at, bool le = false) const {
		return le
			? (u16(at, true) | (u16(at + 2, true) << 16))
			: ((u16(at) << 16) | u16(at + 2));
	}
	[[nodiscard]] QByteArray str(int64 at, int64 size) const {
		return has(at, size) ? data.mid(at, size) : QByteArray();
	}
	[[nodiscard]] bool is(int64 at, const char *prefix) const {
		const auto size = int64(strlen(prefix));
		return has(at, size) && !memcmp(data.constData() + at, prefix, size);
	}
};

class ZipReader {
public:
	explicit ZipReader(const QByteArray &data);

	[[nodiscard]] bool failed() const;
	[[nodiscard]] QByteArray read(const QString &name);
	[[nodiscard]] QByteArray readCurrent();

	template <typename Callback>
	void enumerate(Callback &&callback);

private:
	[[nodiscard]] static bool HasZip64(
		const std::array<char, 1024> &extra,
		uLong size);

	zlib::FileToRead _zip;
	int64 _work = kMaxZipWork;
	int _reads = 0;
	bool _failed = false;

};

ZipReader::ZipReader(const QByteArray &data) : _zip(data) {
	auto entries = 0;
	for (auto status = _zip.goToFirstFile()
		; status == UNZ_OK && !_failed
		; status = _zip.goToNextFile()) {
		_failed = (++entries > kMaxZipEntries);
	}
	_zip.clearError();
}

bool ZipReader::failed() const {
	return _failed;
}

QByteArray ZipReader::read(const QString &name) {
	const auto utf8 = name.toUtf8();
	if (_failed) {
		return {};
	} else if (_zip.locateFile(utf8.constData(), zlib::kCaseSensitive)
		!= UNZ_OK) {
		_zip.clearError();
		return {};
	}
	return readCurrent();
}

QByteArray ZipReader::readCurrent() {
	auto info = unz_file_info();
	auto extra = std::array<char, 1024>();
	if (_failed
		|| ++_reads > kMaxZipReads
		|| _zip.getCurrentFileInfo(
			&info,
			nullptr,
			0,
			extra.data(),
			extra.size(),
			nullptr,
			0) != UNZ_OK
		|| info.size_file_extra > extra.size()
		|| HasZip64(extra, info.size_file_extra)
		|| info.uncompressed_size > uLong(kMaxZipEntry)) {
		_failed = true;
		return {};
	}
	_work -= int64(info.compressed_size) + int64(info.uncompressed_size);
	auto result = (_work >= 0)
		? _zip.readCurrentFileContent(kMaxZipEntry)
		: QByteArray();
	_failed = (_work < 0) || (_zip.error() != UNZ_OK);
	return _failed ? QByteArray() : result;
}

template <typename Callback>
void ZipReader::enumerate(Callback &&callback) {
	for (auto status = _zip.goToFirstFile()
		; status == UNZ_OK && !_failed
		; status = _zip.goToNextFile()) {
		callback(_zip.getCurrentFileName());
	}
	_zip.clearError();
}

bool ZipReader::HasZip64(const std::array<char, 1024> &extra, uLong size) {
	const auto data = QByteArray::fromRawData(extra.data(), size);
	const auto b = Bytes{ data };
	for (auto at = int64(0); b.has(at, 4); at += 4 + b.u16(at + 2, true)) {
		if (b.u16(at, true) == 0x0001) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool IsFFmpeg(const QString &encoder) {
	static const auto version = QRegularExpression(
		u"^Lavf[0-9]+\\.[0-9]+\\.[0-9]+$"_q);
	return version.match(encoder).hasMatch();
}

[[nodiscard]] QString Unescape(const QString &text) {
	auto result = QString();
	result.reserve(text.size());
	for (auto i = 0; i < text.size(); ++i) {
		if (text[i] != u'\\' || i + 1 == text.size()) {
			result.append(text[i]);
			continue;
		}
		const auto next = text[++i];
		result.append((next == u'n')
			? QChar(u'\n')
			: (next == u't')
			? QChar(u'\t')
			: next);
	}
	return result;
}

[[nodiscard]] QStringList SplitRequirements(const QString &value) {
	static const auto separator = QRegularExpression(
		u",(?!\\s*[<>=!~(])"_q);
	auto result = QStringList();
	for (const auto &part : value.split(separator)) {
		const auto trimmed = part.trimmed();
		if (!trimmed.isEmpty()) {
			result.push_back(trimmed);
		}
	}
	return result;
}

[[nodiscard]] PluginMetadata ToMetadata(
		const Fields &fields,
		const QRegularExpression &idExpression,
		const QString &defaultVersion) {
	const auto field = [&](const QString &key, int limit = 1024) {
		return fields.value(key).trimmed().left(limit);
	};
	auto result = PluginMetadata{
		.id = field(u"id"_q),
		.name = field(u"name"_q, 100),
		.description = field(u"description"_q, kMaxDescription),
		.author = field(u"author"_q, 200),
		.version = field(u"version"_q, 32),
		.icon = field(u"icon"_q),
		.minVersion = field(u"min_version"_q),
		.requirements = SplitRequirements(field(u"requirements"_q)),
	};
	if (result.name.isEmpty() || !idExpression.match(result.id).hasMatch()) {
		return {};
	}
	if (result.version.isEmpty()) {
		result.version = defaultVersion;
	}
	return result;
}

[[nodiscard]] QString ExtractPythonField(
		const QString &text,
		const QString &key) {
	// supports "x", 'x', """x""", '''x''' and ("x" "y") concatenation
	static const auto quotedValue = QRegularExpression(
		uR"field((?:"""((?:\\[\s\S]|(?!""")[^\\])*)"""|'''((?:\\[\s\S]|(?!''')[^\\])*)'''|(?!""")"((?:\\.|[^\r\n"\\])*)"|(?!''')'((?:\\.|[^\r\n'\\])*)'))field"_q);
	const auto re = QRegularExpression(
		uR"(__%1__\s*=\s*(?:%2|\((?:\s*%2)+\s*\)))"_q.arg(
			key,
			quotedValue.pattern()));
	const auto match = re.match(text);
	if (!match.hasMatch()) {
		return {};
	}
	auto result = QString();
	auto parts = quotedValue.globalMatch(match.captured());
	while (parts.hasNext()) {
		const auto part = parts.next();
		for (auto i = 1; i <= quotedValue.captureCount(); ++i) {
			if (!part.captured(i).isNull()) {
				result += Unescape(part.captured(i));
				break;
			}
		}
	}
	return result;
}

[[nodiscard]] PluginMetadata ParsePythonPlugin(const QByteArray &data) {
	static const auto id = QRegularExpression(
		u"^[a-zA-Z][a-zA-Z0-9_-]{1,31}$"_q);
	const auto text = QString::fromUtf8(data);
	auto fields = Fields();
	for (const auto &key : {
			u"id"_q,
			u"name"_q,
			u"description"_q,
			u"author"_q,
			u"version"_q,
			u"icon"_q,
			u"min_version"_q,
			u"requirements"_q }) {
		fields.insert(key, ExtractPythonField(text, key));
	}
	return ToMetadata(fields, id, u"1.0"_q);
}

[[nodiscard]] Fields ParseYaml(const QString &text) {
	static const auto keyValue = QRegularExpression(
		uR"(^([A-Za-z_][\w-]*)\s*:(?:\s+(.*?))?\s*$)"_q);
	static const auto doubleQuoted = QRegularExpression(
		uR"re(^"((?:\\.|[^"\\])*)")re"_q);
	static const auto singleQuoted = QRegularExpression(
		uR"(^'((?:''|[^'])*)')"_q);
	static const auto lineBreak = QRegularExpression(
		u"(?<=\\S)\\n(?=\\S)"_q);
	auto result = Fields();
	const auto lines = text.split(u'\n');
	for (auto i = 0; i < lines.size(); ++i) {
		const auto match = keyValue.match(lines[i]);
		if (!match.hasMatch()) {
			continue;
		}
		auto value = match.captured(2);
		const auto doubleMatch = doubleQuoted.match(value);
		const auto singleMatch = singleQuoted.match(value);
		if (value.startsWith(u'|') || value.startsWith(u'>')) {
			const auto folded = value.startsWith(u'>');
			auto block = QStringList();
			while (i + 1 < lines.size()
				&& (lines[i + 1].isEmpty() || lines[i + 1][0].isSpace())) {
				block.push_back(lines[++i].trimmed());
			}
			while (!block.isEmpty() && block.back().isEmpty()) {
				block.pop_back();
			}
			value = block.join(u'\n');
			if (folded) {
				value.replace(lineBreak, u" "_q);
			}
		} else if (doubleMatch.hasMatch()) {
			value = Unescape(doubleMatch.captured(1));
		} else if (singleMatch.hasMatch()) {
			value = singleMatch.captured(1).replace(u"''"_q, u"'"_q);
		} else {
			const auto comment = value.startsWith(u'#')
				? 0
				: value.indexOf(u" #"_q);
			value = value.left(comment).trimmed();
		}
		result.insert(match.captured(1), value);
	}
	return result;
}

[[nodiscard]] Fields ParseData(const QString &name, const QByteArray &data) {
	if (!name.endsWith(u".json"_q, Qt::CaseInsensitive)) {
		return ParseYaml(QString::fromUtf8(data));
	}
	auto result = Fields();
	const auto object = QJsonDocument::fromJson(data).object();
	for (auto i = object.begin(); i != object.end(); ++i) {
		result.insert(i.key(), i.value().toVariant().toString());
	}
	return result;
}

[[nodiscard]] Fields ReadZipFields(
		ZipReader &zip,
		const QStringList &names) {
	for (const auto &name : names) {
		const auto data = zip.read(name);
		if (zip.failed()) {
			return {};
		} else if (!data.isEmpty()) {
			return ParseData(name, data);
		}
	}
	return {};
}

[[nodiscard]] QString ResolveDescription(
		ZipReader &zip,
		QString folder,
		const QString &description) {
	if (folder.isEmpty() || !description.contains(u'{')) {
		return description;
	}
	while (folder.endsWith(u'/')) {
		folder.chop(1);
	}
	folder += u'/';
	const auto language = Lang::Id().toLower();
	auto current = Fields();
	auto english = Fields();
	zip.enumerate([&](const QString &name) {
		const auto file = name.mid(folder.size());
		if (!name.startsWith(folder)
			|| file.isEmpty()
			|| file.contains(u'/')) {
			return;
		}
		const auto parts = file.section(u'.', 0, 0).split(u'_');
		const auto locale = (parts.size() > 1)
			? parts.back().toLower()
			: u"en"_q;
		const auto target = (locale == language)
			? &current
			: (locale == u"en"_q)
			? &english
			: nullptr;
		if (target) {
			target->insert(ParseData(file, zip.readCurrent()));
		}
	});

	static const auto placeholder = QRegularExpression(u"\\{([^}]+)\\}"_q);
	auto result = QString();
	auto offset = qsizetype(0);
	auto matches = placeholder.globalMatch(description);
	while (matches.hasNext() && result.size() < kMaxDescription) {
		const auto match = matches.next();
		const auto key = match.captured(1);
		result += description.mid(offset, match.capturedStart() - offset);
		result += current.value(key, english.value(key, key));
		offset = match.capturedEnd();
	}
	return result + description.mid(offset);
}

[[nodiscard]] bool IsElyxFile(const QString &filename) {
	return filename.endsWith(u".elyx"_q, Qt::CaseInsensitive)
		|| filename.endsWith(u".eaf"_q, Qt::CaseInsensitive);
}

[[nodiscard]] PluginMetadata ParseElyx(const QByteArray &data) {
	static const auto id = QRegularExpression(u"^[a-zA-Z0-9_]{2,32}$"_q);
	ZipReader zip(data);
	const auto refmap = ReadZipFields(
		zip,
		{ u"refmap.yaml"_q, u"refmap.yml"_q, u"refmap.json"_q });
	const auto path = refmap.value(u"metainfo"_q);
	const auto raw = path.isEmpty()
		? ReadZipFields(
			zip,
			{ u"metainfo.yaml"_q, u"metainfo.yml"_q, u"metainfo.json"_q })
		: ReadZipFields(zip, { path });
	auto fields = Fields();
	for (auto i = raw.begin(); i != raw.end(); ++i) {
		fields.insert(QString(i.key()).remove(u"__"_q), i.value());
	}
	fields.insert(u"description"_q, ResolveDescription(
		zip,
		refmap.value(u"strings"_q),
		fields.value(u"description"_q)));
	return zip.failed() ? PluginMetadata() : ToMetadata(fields, id, u"1.0.0"_q);
}

struct Icc {
	uint32 length = 0;
	uint32 version = 0;
	uint32 year = 0;
	QString description;
};

[[nodiscard]] QString IccDescription(const Bytes &b, int64 profile) {
	const auto tags = std::min(b.u32(profile + 128), 64U);
	for (auto i = int64(0); i != tags; ++i) {
		const auto entry = profile + 132 + i * 12;
		if (!b.has(entry, 12)) {
			break;
		} else if (!b.is(entry, "desc")) {
			continue;
		}
		const auto offset = profile + b.u32(entry + 4);
		const auto size = int64(b.u32(entry + 8));
		if (size < 12 || !b.has(offset, size)) {
			break;
		} else if (b.is(offset, "desc")) {
			const auto length = std::min(
				int64(b.u32(offset + 8)) - 1,
				size - 12);
			return (length > 0)
				? QString::fromLatin1(b.str(offset + 12, length))
				: QString();
		} else if (b.is(offset, "mluc")) {
			const auto length = std::min(int64(b.u32(offset + 20)), int64(512));
			const auto string = offset + b.u32(offset + 24);
			if (string + length > offset + size) {
				break;
			}
			auto result = QString();
			for (auto j = int64(0); j + 2 <= length; j += 2) {
				result.append(QChar(char16_t(b.u16(string + j))));
			}
			return result;
		}
		break;
	}
	return {};
}

[[nodiscard]] int StandardQuality(const Bytes &b, int64 at) {
	for (auto quality = 100; quality > 0; --quality) {
		const auto scale = (quality < 50)
			? (5000 / quality)
			: (200 - quality * 2);
		auto i = 0;
		while (i != 64
			&& b.u8(at + i) == uint32(std::clamp(
				(kLumaZigzag[i] * scale + 50) / 100,
				1,
				255))) {
			++i;
		}
		if (i == 64) {
			return quality;
		}
	}
	return -1;
}

[[nodiscard]] std::optional<GeoPoint> ExifLocation(
		const Bytes &b,
		int64 tiff) {
	const auto le = b.is(tiff, "II");
	if (!le && !b.is(tiff, "MM")) {
		return std::nullopt;
	}
	const auto u16 = [&](int64 at) { return b.u16(tiff + at, le); };
	const auto u32 = [&](int64 at) { return b.u32(tiff + at, le); };
	const auto find = [&](int64 ifd, uint32 tag) {
		for (auto i = int64(0), count = int64(u16(ifd)); i != count; ++i) {
			const auto entry = ifd + 2 + i * 12;
			if (!b.has(tiff + entry, 12)) {
				break;
			} else if (u16(entry) == tag) {
				return entry;
			}
		}
		return int64(-1);
	};
	const auto gps = find(u32(4), 0x8825);
	if (gps < 0) {
		return std::nullopt;
	}
	const auto ifd = int64(u32(gps + 8));
	const auto coordinate = [&](uint32 tag, char negative) {
		const auto ref = find(ifd, tag);
		const auto value = find(ifd, tag + 1);
		if (ref < 0
			|| value < 0
			|| u16(value + 2) != 5
			|| u32(value + 4) != 3) {
			return std::optional<float64>();
		}
		const auto at = int64(u32(value + 8));
		auto result = 0.;
		for (auto i = 0, divider = 1; i != 3; ++i, divider *= 60) {
			const auto denominator = u32(at + i * 8 + 4);
			if (!b.has(tiff + at + i * 8, 8) || !denominator) {
				return std::optional<float64>();
			}
			result += float64(u32(at + i * 8)) / denominator / divider;
		}
		return std::make_optional(
			(b.u8(tiff + ref + 8) == uchar(negative)) ? -result : result);
	};
	const auto latitude = coordinate(1, 'S');
	const auto longitude = coordinate(3, 'W');
	if (!latitude
		|| !longitude
		|| std::abs(*latitude) > 90.
		|| std::abs(*longitude) > 180.
		|| (!*latitude && !*longitude)) {
		return std::nullopt;
	}
	return GeoPoint{ *latitude, *longitude };
}

[[nodiscard]] QString PhotoPlatform(
		int units,
		uint32 density,
		int quality,
		const Icc &icc) {
	const auto skia = (icc.version == 0x0430 && icc.year == 2016)
		|| icc.description.startsWith(u"Google/Skia/"_q);
	if (units < 0) {
		return {};
	} else if (!units) {
		return (density != 1)
			? QString()
			: skia
			? u"Android"_q
			: (icc.length || (quality != 72 && quality != 75))
			? QString()
			: (quality == 72)
			? u"iOS"_q
			: u"macOS"_q;
	} else if (units == 1 && density == 72) {
		return skia
			? u"Android"_q
			: (icc.version == 0x0240)
			? u"macOS"_q
			: (icc.version == 0x0440 && icc.length == 480)
			? u"Desktop"_q
			: QString();
	}
	return (icc.version == 0x0240) ? u"macOS"_q : u"Desktop"_q;
}

[[nodiscard]] QString VoicePlatform(const QString &vendor) {
	static const auto known = base::flat_map<QString, QString>{
		{ u"libopus unknown-fixed"_q, u"Android"_q },
		{ u"libopus 1.5.1"_q, u"iOS"_q },
		{ u"libopus 1.3.1-fixed"_q, u"macOS"_q },
		{ u"libopus unknown"_q, u"Telegram X"_q },
		{ u"tweb"_q, u"Web K"_q },
		{ u"telegram-web-a"_q, u"Web A"_q },
	};
	const auto i = known.find(vendor);
	return (i != known.end())
		? i->second
		: IsFFmpeg(vendor)
		? u"Desktop"_q
		: QString();
}

struct Mp4Track {
	QByteArray type;
	QByteArray name;
	std::optional<QByteArray> language;
	bool media = false;
};

struct Mp4 {
	QByteArray major;
	uint32 minor = 0;
	QByteArrayList brands;
	std::optional<Mp4Track> video;
	std::optional<Mp4Track> audio;
	std::optional<QByteArray> encoder;
	bool movie = false;
	bool fragmented = false;
	int boxes = 0;
};

[[nodiscard]] bool ReadBoxes(
		const Bytes &b,
		int64 at,
		int64 end,
		const QByteArray &parent,
		Mp4 &mp4,
		Mp4Track *track) {
	while (at < end) {
		if (++mp4.boxes > kMaxMp4Boxes || end - at < 8) {
			return false;
		}
		const auto type = b.str(at + 4, 4);
		auto size = int64(b.u32(at));
		auto header = int64(8);
		if (size == 1) {
			const auto large = (uint64(b.u32(at + 8)) << 32)
				| b.u32(at + 12);
			if (end - at < 16 || large > uint64(end - at)) {
				return false;
			}
			size = int64(large);
			header = 16;
		} else if (!size) {
			size = end - at;
		}
		if (size < header || size > end - at) {
			return false;
		}
		const auto from = at + header;
		const auto payload = size - header;
		at += size;
		const auto inner = [&](int64 skip, Mp4Track *into) {
			return ReadBoxes(b, from + skip, at, type, mp4, into);
		};
		if (type == "ftyp" && parent.isEmpty()) {
			if (!mp4.major.isEmpty()
				|| payload < 8
				|| payload > 256
				|| payload % 4) {
				return false;
			}
			mp4.major = b.str(from, 4);
			mp4.minor = b.u32(from + 4);
			for (auto i = from + 8; i < at; i += 4) {
				mp4.brands.push_back(b.str(i, 4));
			}
		} else if (type == "moov" && parent.isEmpty()) {
			if (std::exchange(mp4.movie, true) || !inner(0, nullptr)) {
				return false;
			}
		} else if (type == "trak" && parent == "moov") {
			auto next = Mp4Track();
			if (!inner(0, &next)) {
				return false;
			}
			const auto target = (next.type == "vide")
				? &mp4.video
				: (next.type == "soun")
				? &mp4.audio
				: nullptr;
			if (target && *target) {
				return false;
			} else if (target) {
				*target = std::move(next);
			}
		} else if (type == "mdia" && parent == "trak" && track) {
			if (std::exchange(track->media, true) || !inner(0, track)) {
				return false;
			}
		} else if (type == "hdlr" && parent == "mdia" && track) {
			if (!track->type.isEmpty()
				|| payload < 24
				|| payload > 256
				|| b.u32(from)) {
				return false;
			}
			track->type = b.str(from + 8, 4);
			track->name = b.str(from + 24, payload - 24);
			const auto zero = track->name.indexOf('\0');
			if (zero >= 0) {
				track->name.truncate(zero);
			}
		} else if (type == "mdhd" && parent == "mdia" && track) {
			const auto version = b.u32(from);
			const auto offset = version ? 32 : 20;
			if (track->language
				|| (version && version != 0x01000000)
				|| payload < offset + 4) {
				return false;
			}
			const auto code = b.u16(from + offset);
			auto language = QByteArray();
			for (const auto shift : { 10, 5, 0 }) {
				language.append(char(((code >> shift) & 31) + 96));
			}
			track->language = language;
		} else if (type == "udta" && parent == "moov") {
			if (!inner(0, nullptr)) {
				return false;
			}
		} else if (type == "meta" && (parent == "udta" || parent == "moov")) {
			if (payload < 4 || b.u32(from) || !inner(4, nullptr)) {
				return false;
			}
		} else if ((type == "ilst" && parent == "meta")
			|| (type == "\xA9too" && parent == "ilst")) {
			if (!inner(0, nullptr)) {
				return false;
			}
		} else if (type == "data" && parent == "\xA9too") {
			if (mp4.encoder
				|| payload < 8
				|| payload > 1024
				|| b.u32(from) != 1) {
				return false;
			}
			mp4.encoder = b.str(from + 8, payload - 8);
		} else if (type == "mvex" || type == "moof") {
			mp4.fragmented = true;
		}
	}
	return true;
}

[[nodiscard]] QString RoundVideoPlatform(const Mp4 &mp4) {
	const auto &video = *mp4.video;
	const auto &audio = *mp4.audio;
	const auto brands = [&](std::initializer_list<const char*> list) {
		return (mp4.brands.size() == qsizetype(list.size()))
			&& ranges::all_of(list, [&](const char *brand) {
				return mp4.brands.contains(brand);
			});
	};
	const auto tracks = [&](
			const char *videoName,
			const char *audioName,
			const char *language) {
		return (video.name == videoName)
			&& (audio.name == audioName)
			&& (video.language == language)
			&& (audio.language == language);
	};
	const auto ffmpeg = mp4.encoder
		&& IsFFmpeg(QString::fromUtf8(*mp4.encoder));
	if (mp4.major == "isom"
		&& mp4.minor == 512
		&& brands({ "isom", "iso2", "avc1", "mp41" })) {
		if (!mp4.encoder && tracks("VideoHandle", "SoundHandle", "eng")) {
			return u"Android"_q;
		} else if (ffmpeg && tracks("VideoHandler", "SoundHandler", "und")) {
			return u"Desktop"_q;
		}
	}
	return (!mp4.encoder
		&& mp4.major == "mp42"
		&& mp4.minor == 1
		&& brands({ "isom", "mp41", "mp42" })
		&& tracks("Core Media Video", "Core Media Audio", "und"))
		? u"iOS"_q
		: QString();
}

} // namespace

bool IsPluginFile(const QString &filename) {
	return filename.endsWith(u".plugin"_q, Qt::CaseInsensitive)
		|| IsElyxFile(filename);
}

PluginMetadata ParsePlugin(const QString &filename, const QByteArray &data) {
	return IsElyxFile(filename) ? ParseElyx(data) : ParsePythonPlugin(data);
}

QString PipPackageName(const QString &requirement) {
	static const auto name = QRegularExpression(
		u"^[A-Za-z0-9](?:[A-Za-z0-9._-]*[A-Za-z0-9])?"_q);
	return name.match(requirement.trimmed()).captured();
}

MediaDetails ParsePhoto(const QByteArray &data) {
	const auto b = Bytes{ data };
	if (b.u16(0) != 0xFFD8) {
		return {};
	}
	auto result = MediaDetails();
	auto units = -1;
	auto density = uint32(0);
	auto quality = -1;
	auto table = false;
	auto icc = Icc();
	const auto end = std::min(int64(data.size()), kMaxScan);
	for (auto at = int64(2); at + 4 <= end;) {
		const auto marker = b.u8(at + 1);
		if (b.u8(at) != 0xFF || marker == 0xD9 || marker == 0xDA) {
			break;
		} else if (marker == 0xFF) {
			++at;
			continue;
		} else if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
			at += 2;
			continue;
		}
		const auto size = int64(b.u16(at + 2)) - 2;
		if (size < 0 || !b.has(at + 4, size)) {
			break;
		}
		const auto segment = QByteArray::fromRawData(
			data.constData() + at + 4,
			size);
		const auto s = Bytes{ segment };
		if (marker == 0xE0 && s.has(0, 14) && s.is(0, "JFIF")) {
			units = s.u8(7);
			density = s.u16(8);
		} else if (marker == 0xE1 && !result.location && s.is(0, "Exif")) {
			result.location = ExifLocation(s, 6);
		} else if (marker == 0xE2
			&& !icc.length
			&& s.has(0, 50)
			&& s.is(0, "ICC_PROFILE")) {
			icc = Icc{
				.length = s.u32(14),
				.version = s.u16(22),
				.year = s.u16(38),
				.description = IccDescription(s, 14),
			};
		} else if (marker == 0xDB) {
			for (auto offset = int64(0); offset < size;) {
				const auto precision = s.u8(offset) >> 4;
				const auto length = precision ? 128 : 64;
				if (!s.has(offset + 1, length)) {
					break;
				} else if (!table && !precision && !(s.u8(offset) & 0x0F)) {
					table = true;
					quality = StandardQuality(s, offset + 1);
				}
				offset += 1 + length;
			}
		}
		at += 4 + size;
	}
	result.platform = PhotoPlatform(units, density, quality, icc);
	return result;
}

MediaDetails ParseVoice(const QByteArray &data) {
	const auto b = Bytes{ data };
	auto packet = QByteArray();
	auto first = true;
	for (auto at = int64(0); at < kMaxScan && b.is(at, "OggS");) {
		const auto segments = b.u8(at + 26);
		auto body = at + 27 + segments;
		for (auto i = uint32(0); i != segments; ++i) {
			const auto lace = b.u8(at + 27 + i);
			if (!b.has(body, lace)) {
				return {};
			}
			packet += b.str(body, lace);
			body += lace;
			if (lace == 255) {
				continue;
			}
			const auto p = Bytes{ packet };
			if (first && !p.is(0, "OpusHead")) {
				return {};
			} else if (!first) {
				const auto length = int64(p.u32(8, true));
				if (!p.is(0, "OpusTags") || !p.has(12, length)) {
					return {};
				}
				return {
					.platform = VoicePlatform(
						QString::fromUtf8(p.str(12, length))),
				};
			}
			first = false;
			packet.clear();
		}
		at = body;
	}
	return {};
}

MediaDetails ParseRoundVideo(const QByteArray &data) {
	auto mp4 = Mp4();
	if (!ReadBoxes(Bytes{ data }, 0, data.size(), QByteArray(), mp4, nullptr)
		|| mp4.fragmented
		|| !mp4.video
		|| !mp4.audio) {
		return {};
	}
	return { .platform = RoundVideoPlatform(mp4) };
}

} // namespace AyuMetadata
