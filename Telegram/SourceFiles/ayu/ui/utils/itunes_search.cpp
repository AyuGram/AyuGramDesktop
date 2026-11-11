// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/utils/itunes_search.h"

#include <QtCore/QCache>
#include <QtCore/QEventLoop>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtCore/QUrlQuery>
#include <QtGui/QImage>
#include <QtGui/QPixmap>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <mutex>

namespace Ayu::Ui::Itunes {
namespace {

constexpr auto kCacheSize = 50;

struct ItunesTrack {
	QString trackName;
	QString artistName;
	QString collectionName;
	QString artworkUrl100;
};

struct CacheEntry {
	QPixmap pix;
};

struct TracksEntry {
	QList<ItunesTrack> tracks;
};

using ReplyPtr = std::unique_ptr<QNetworkReply, void(*)(QNetworkReply*)>;

std::mutex &CacheMutex() {
	static auto m = std::mutex();
	return m;
}

QCache<QString, CacheEntry> &Cache() {
	static auto c = QCache<QString, CacheEntry>(kCacheSize);
	return c;
}

QCache<QString, TracksEntry> &TracksCache() {
	static auto c = QCache<QString, TracksEntry>(kCacheSize);
	return c;
}

QString TranslitSafe(const QString &s) {
	static const auto trMap = [] {
		auto m = QHash<QChar, QString>();
		m.reserve(487); // 488
		m.insert(QChar(u'ȼ'), u"c"_q);
		m.insert(QChar(u'ᶇ'), u"n"_q);
		m.insert(QChar(u'ɖ'), u"d"_q);
		m.insert(QChar(u'ỿ'), u"y"_q);
		m.insert(QChar(u'ᴓ'), u"o"_q);
		m.insert(QChar(u'ø'), u"o"_q);
		m.insert(QChar(u'ḁ'), u"a"_q);
		m.insert(QChar(u'ʯ'), u"h"_q);
		m.insert(QChar(u'ŷ'), u"y"_q);
		m.insert(QChar(u'ʞ'), u"k"_q);
		m.insert(QChar(u'ừ'), u"u"_q);
		m.insert(QChar(u'ꜳ'), u"aa"_q);
		m.insert(QChar(u'ĳ'), u"ij"_q);
		m.insert(QChar(u'ḽ'), u"l"_q);
		m.insert(QChar(u'ɪ'), u"i"_q);
		m.insert(QChar(u'ḇ'), u"b"_q);
		m.insert(QChar(u'ʀ'), u"r"_q);
		m.insert(QChar(u'ě'), u"e"_q);
		m.insert(QChar(u'ﬃ'), u"ffi"_q);
		m.insert(QChar(u'ơ'), u"o"_q);
		m.insert(QChar(u'ⱹ'), u"r"_q);
		m.insert(QChar(u'ồ'), u"o"_q);
		m.insert(QChar(u'ǐ'), u"i"_q);
		m.insert(QChar(u'ꝕ'), u"p"_q);
		m.insert(QChar(u'ý'), u"y"_q);
		m.insert(QChar(u'ḝ'), u"e"_q);
		m.insert(QChar(u'ₒ'), u"o"_q);
		m.insert(QChar(u'ⱥ'), u"a"_q);
		m.insert(QChar(u'ʙ'), u"b"_q);
		m.insert(QChar(u'ḛ'), u"e"_q);
		m.insert(QChar(u'ƈ'), u"c"_q);
		m.insert(QChar(u'ɦ'), u"h"_q);
		m.insert(QChar(u'ᵬ'), u"b"_q);
		m.insert(QChar(u'ṣ'), u"s"_q);
		m.insert(QChar(u'đ'), u"d"_q);
		m.insert(QChar(u'ỗ'), u"o"_q);
		m.insert(QChar(u'ɟ'), u"j"_q);
		m.insert(QChar(u'ẚ'), u"a"_q);
		m.insert(QChar(u'ɏ'), u"y"_q);
		m.insert(QChar(u'ʌ'), u"v"_q);
		m.insert(QChar(u'ꝓ'), u"p"_q);
		m.insert(QChar(u'ﬁ'), u"fi"_q);
		m.insert(QChar(u'ᶄ'), u"k"_q);
		m.insert(QChar(u'ḏ'), u"d"_q);
		m.insert(QChar(u'ᴌ'), u"l"_q);
		m.insert(QChar(u'ė'), u"e"_q);
		m.insert(QChar(u'ᴋ'), u"k"_q);
		m.insert(QChar(u'ċ'), u"c"_q);
		m.insert(QChar(u'ʁ'), u"r"_q);
		m.insert(QChar(u'ƕ'), u"hv"_q);
		m.insert(QChar(u'ƀ'), u"b"_q);
		m.insert(QChar(u'ṍ'), u"o"_q);
		m.insert(QChar(u'ȣ'), u"ou"_q);
		m.insert(QChar(u'ǰ'), u"j"_q);
		m.insert(QChar(u'ᶃ'), u"g"_q);
		m.insert(QChar(u'ṋ'), u"n"_q);
		m.insert(QChar(u'ɉ'), u"j"_q);
		m.insert(QChar(u'ǧ'), u"g"_q);
		m.insert(QChar(u'ǳ'), u"dz"_q);
		m.insert(QChar(u'ź'), u"z"_q);
		m.insert(QChar(u'ꜷ'), u"au"_q);
		m.insert(QChar(u'ǖ'), u"u"_q);
		m.insert(QChar(u'ᵹ'), u"g"_q);
		m.insert(QChar(u'ȯ'), u"o"_q);
		m.insert(QChar(u'ɐ'), u"a"_q);
		m.insert(QChar(u'ą'), u"a"_q);
		m.insert(QChar(u'õ'), u"o"_q);
		m.insert(QChar(u'ɻ'), u"r"_q);
		m.insert(QChar(u'ꝍ'), u"o"_q);
		m.insert(QChar(u'ǟ'), u"a"_q);
		m.insert(QChar(u'ȴ'), u"l"_q);
		m.insert(QChar(u'ʂ'), u"s"_q);
		m.insert(QChar(u'ﬂ'), u"fl"_q);
		m.insert(QChar(u'ȉ'), u"i"_q);
		m.insert(QChar(u'ⱻ'), u"e"_q);
		m.insert(QChar(u'ṉ'), u"n"_q);
		m.insert(QChar(u'ï'), u"i"_q);
		m.insert(QChar(u'ñ'), u"n"_q);
		m.insert(QChar(u'ᴉ'), u"i"_q);
		m.insert(QChar(u'ʇ'), u"t"_q);
		m.insert(QChar(u'ẓ'), u"z"_q);
		m.insert(QChar(u'ỷ'), u"y"_q);
		m.insert(QChar(u'ȳ'), u"y"_q);
		m.insert(QChar(u'ṩ'), u"s"_q);
		m.insert(QChar(u'ɽ'), u"r"_q);
		m.insert(QChar(u'ĝ'), u"g"_q);
		m.insert(QChar(u'ᴝ'), u"u"_q);
		m.insert(QChar(u'ḳ'), u"k"_q);
		m.insert(QChar(u'ꝫ'), u"et"_q);
		m.insert(QChar(u'ī'), u"i"_q);
		m.insert(QChar(u'ť'), u"t"_q);
		m.insert(QChar(u'ꜿ'), u"c"_q);
		m.insert(QChar(u'ʟ'), u"l"_q);
		m.insert(QChar(u'ꜹ'), u"av"_q);
		m.insert(QChar(u'û'), u"u"_q);
		m.insert(QChar(u'æ'), u"ae"_q);
		m.insert(QChar(u'ă'), u"a"_q);
		m.insert(QChar(u'ǘ'), u"u"_q);
		m.insert(QChar(u'ꞅ'), u"s"_q);
		m.insert(QChar(u'ᵣ'), u"r"_q);
		m.insert(QChar(u'ᴀ'), u"a"_q);
		m.insert(QChar(u'ƃ'), u"b"_q);
		m.insert(QChar(u'ḩ'), u"h"_q);
		m.insert(QChar(u'ṧ'), u"s"_q);
		m.insert(QChar(u'ₑ'), u"e"_q);
		m.insert(QChar(u'ʜ'), u"h"_q);
		m.insert(QChar(u'ẋ'), u"x"_q);
		m.insert(QChar(u'ꝅ'), u"k"_q);
		m.insert(QChar(u'ḋ'), u"d"_q);
		m.insert(QChar(u'ƣ'), u"oi"_q);
		m.insert(QChar(u'ꝑ'), u"p"_q);
		m.insert(QChar(u'ħ'), u"h"_q);
		m.insert(QChar(u'ⱴ'), u"v"_q);
		m.insert(QChar(u'ẇ'), u"w"_q);
		m.insert(QChar(u'ǹ'), u"n"_q);
		m.insert(QChar(u'ɯ'), u"m"_q);
		m.insert(QChar(u'ɡ'), u"g"_q);
		m.insert(QChar(u'ɴ'), u"n"_q);
		m.insert(QChar(u'ᴘ'), u"p"_q);
		m.insert(QChar(u'ᵥ'), u"v"_q);
		m.insert(QChar(u'ū'), u"u"_q);
		m.insert(QChar(u'ḃ'), u"b"_q);
		m.insert(QChar(u'ṗ'), u"p"_q);
		m.insert(QChar(u'å'), u"a"_q);
		m.insert(QChar(u'ɕ'), u"c"_q);
		m.insert(QChar(u'ọ'), u"o"_q);
		m.insert(QChar(u'ắ'), u"a"_q);
		m.insert(QChar(u'ƒ'), u"f"_q);
		m.insert(QChar(u'ǣ'), u"ae"_q);
		m.insert(QChar(u'ꝡ'), u"vy"_q);
		m.insert(QChar(u'ﬀ'), u"ff"_q);
		m.insert(QChar(u'ᶉ'), u"r"_q);
		m.insert(QChar(u'ô'), u"o"_q);
		m.insert(QChar(u'ǿ'), u"o"_q);
		m.insert(QChar(u'ṳ'), u"u"_q);
		m.insert(QChar(u'ȥ'), u"z"_q);
		m.insert(QChar(u'ḟ'), u"f"_q);
		m.insert(QChar(u'ḓ'), u"d"_q);
		m.insert(QChar(u'ȇ'), u"e"_q);
		m.insert(QChar(u'ȕ'), u"u"_q);
		m.insert(QChar(u'ȵ'), u"n"_q);
		m.insert(QChar(u'ʠ'), u"q"_q);
		m.insert(QChar(u'ấ'), u"a"_q);
		m.insert(QChar(u'ǩ'), u"k"_q);
		m.insert(QChar(u'ĩ'), u"i"_q);
		m.insert(QChar(u'ṵ'), u"u"_q);
		m.insert(QChar(u'ŧ'), u"t"_q);
		m.insert(QChar(u'ɾ'), u"r"_q);
		m.insert(QChar(u'ƙ'), u"k"_q);
		m.insert(QChar(u'ṫ'), u"t"_q);
		m.insert(QChar(u'ꝗ'), u"q"_q);
		m.insert(QChar(u'ậ'), u"a"_q);
		m.insert(QChar(u'ʄ'), u"j"_q);
		m.insert(QChar(u'ƚ'), u"l"_q);
		m.insert(QChar(u'ᶂ'), u"f"_q);
		m.insert(QChar(u'ᵴ'), u"s"_q);
		m.insert(QChar(u'ꞃ'), u"r"_q);
		m.insert(QChar(u'ᶌ'), u"v"_q);
		m.insert(QChar(u'ɵ'), u"o"_q);
		m.insert(QChar(u'ḉ'), u"c"_q);
		m.insert(QChar(u'ᵤ'), u"u"_q);
		m.insert(QChar(u'ẑ'), u"z"_q);
		m.insert(QChar(u'ṹ'), u"u"_q);
		m.insert(QChar(u'ň'), u"n"_q);
		m.insert(QChar(u'ʍ'), u"w"_q);
		m.insert(QChar(u'ầ'), u"a"_q);
		m.insert(QChar(u'ǉ'), u"lj"_q);
		m.insert(QChar(u'ɓ'), u"b"_q);
		m.insert(QChar(u'ɼ'), u"r"_q);
		m.insert(QChar(u'ò'), u"o"_q);
		m.insert(QChar(u'ẘ'), u"w"_q);
		m.insert(QChar(u'ɗ'), u"d"_q);
		m.insert(QChar(u'ꜽ'), u"ay"_q);
		m.insert(QChar(u'ư'), u"u"_q);
		m.insert(QChar(u'ᶀ'), u"b"_q);
		m.insert(QChar(u'ǜ'), u"u"_q);
		m.insert(QChar(u'ẹ'), u"e"_q);
		m.insert(QChar(u'ǡ'), u"a"_q);
		m.insert(QChar(u'ɥ'), u"h"_q);
		m.insert(QChar(u'ṏ'), u"o"_q);
		m.insert(QChar(u'ǔ'), u"u"_q);
		m.insert(QChar(u'ʎ'), u"y"_q);
		m.insert(QChar(u'ȱ'), u"o"_q);
		m.insert(QChar(u'ệ'), u"e"_q);
		m.insert(QChar(u'ế'), u"e"_q);
		m.insert(QChar(u'ĭ'), u"i"_q);
		m.insert(QChar(u'ⱸ'), u"e"_q);
		m.insert(QChar(u'ṯ'), u"t"_q);
		m.insert(QChar(u'ᶑ'), u"d"_q);
		m.insert(QChar(u'ḧ'), u"h"_q);
		m.insert(QChar(u'ṥ'), u"s"_q);
		m.insert(QChar(u'ë'), u"e"_q);
		m.insert(QChar(u'ᴍ'), u"m"_q);
		m.insert(QChar(u'ö'), u"o"_q);
		m.insert(QChar(u'é'), u"e"_q);
		m.insert(QChar(u'ı'), u"i"_q);
		m.insert(QChar(u'ď'), u"d"_q);
		m.insert(QChar(u'ᵯ'), u"m"_q);
		m.insert(QChar(u'ỵ'), u"y"_q);
		m.insert(QChar(u'ŵ'), u"w"_q);
		m.insert(QChar(u'ề'), u"e"_q);
		m.insert(QChar(u'ứ'), u"u"_q);
		m.insert(QChar(u'ƶ'), u"z"_q);
		m.insert(QChar(u'ĵ'), u"j"_q);
		m.insert(QChar(u'ḍ'), u"d"_q);
		m.insert(QChar(u'ŭ'), u"u"_q);
		m.insert(QChar(u'ʝ'), u"j"_q);
		m.insert(QChar(u'ê'), u"e"_q);
		m.insert(QChar(u'ǚ'), u"u"_q);
		m.insert(QChar(u'ġ'), u"g"_q);
		m.insert(QChar(u'ṙ'), u"r"_q);
		m.insert(QChar(u'ƞ'), u"n"_q);
		m.insert(QChar(u'ḗ'), u"e"_q);
		m.insert(QChar(u'ẝ'), u"s"_q);
		m.insert(QChar(u'ᶁ'), u"d"_q);
		m.insert(QChar(u'ķ'), u"k"_q);
		m.insert(QChar(u'ᴂ'), u"ae"_q);
		m.insert(QChar(u'ɘ'), u"e"_q);
		m.insert(QChar(u'ợ'), u"o"_q);
		m.insert(QChar(u'ḿ'), u"m"_q);
		m.insert(QChar(u'ꜰ'), u"f"_q);
		m.insert(QChar(u'ẵ'), u"a"_q);
		m.insert(QChar(u'ꝏ'), u"oo"_q);
		m.insert(QChar(u'ᶆ'), u"m"_q);
		m.insert(QChar(u'ᵽ'), u"p"_q);
		m.insert(QChar(u'ữ'), u"u"_q);
		m.insert(QChar(u'ⱪ'), u"k"_q);
		m.insert(QChar(u'ḥ'), u"h"_q);
		m.insert(QChar(u'ţ'), u"t"_q);
		m.insert(QChar(u'ᵱ'), u"p"_q);
		m.insert(QChar(u'ṁ'), u"m"_q);
		m.insert(QChar(u'á'), u"a"_q);
		m.insert(QChar(u'ᴎ'), u"n"_q);
		m.insert(QChar(u'ꝟ'), u"v"_q);
		m.insert(QChar(u'è'), u"e"_q);
		m.insert(QChar(u'ᶎ'), u"z"_q);
		m.insert(QChar(u'ꝺ'), u"d"_q);
		m.insert(QChar(u'ᶈ'), u"p"_q);
		m.insert(QChar(u'ɫ'), u"l"_q);
		m.insert(QChar(u'ᴢ'), u"z"_q);
		m.insert(QChar(u'ɱ'), u"m"_q);
		m.insert(QChar(u'ṝ'), u"r"_q);
		m.insert(QChar(u'ṽ'), u"v"_q);
		m.insert(QChar(u'ũ'), u"u"_q);
		m.insert(QChar(u'ß'), u"ss"_q);
		m.insert(QChar(u'ĥ'), u"h"_q);
		m.insert(QChar(u'ᵵ'), u"t"_q);
		m.insert(QChar(u'ʐ'), u"z"_q);
		m.insert(QChar(u'ṟ'), u"r"_q);
		m.insert(QChar(u'ɲ'), u"n"_q);
		m.insert(QChar(u'à'), u"a"_q);
		m.insert(QChar(u'ẙ'), u"y"_q);
		m.insert(QChar(u'ỳ'), u"y"_q);
		m.insert(QChar(u'ᴔ'), u"oe"_q);
		m.insert(QChar(u'ₓ'), u"x"_q);
		m.insert(QChar(u'ȗ'), u"u"_q);
		m.insert(QChar(u'ⱼ'), u"j"_q);
		m.insert(QChar(u'ẫ'), u"a"_q);
		m.insert(QChar(u'ʑ'), u"z"_q);
		m.insert(QChar(u'ẛ'), u"s"_q);
		m.insert(QChar(u'ḭ'), u"i"_q);
		m.insert(QChar(u'ꜵ'), u"ao"_q);
		m.insert(QChar(u'ɀ'), u"z"_q);
		m.insert(QChar(u'ÿ'), u"y"_q);
		m.insert(QChar(u'ǝ'), u"e"_q);
		m.insert(QChar(u'ǭ'), u"o"_q);
		m.insert(QChar(u'ᴅ'), u"d"_q);
		m.insert(QChar(u'ᶅ'), u"l"_q);
		m.insert(QChar(u'ù'), u"u"_q);
		m.insert(QChar(u'ạ'), u"a"_q);
		m.insert(QChar(u'ḅ'), u"b"_q);
		m.insert(QChar(u'ụ'), u"u"_q);
		m.insert(QChar(u'ằ'), u"a"_q);
		m.insert(QChar(u'ᴛ'), u"t"_q);
		m.insert(QChar(u'ƴ'), u"y"_q);
		m.insert(QChar(u'ⱦ'), u"t"_q);
		m.insert(QChar(u'ⱡ'), u"l"_q);
		m.insert(QChar(u'ȷ'), u"j"_q);
		m.insert(QChar(u'ᵶ'), u"z"_q);
		m.insert(QChar(u'ḫ'), u"h"_q);
		m.insert(QChar(u'ⱳ'), u"w"_q);
		m.insert(QChar(u'ḵ'), u"k"_q);
		m.insert(QChar(u'ờ'), u"o"_q);
		m.insert(QChar(u'î'), u"i"_q);
		m.insert(QChar(u'ģ'), u"g"_q);
		m.insert(QChar(u'ȅ'), u"e"_q);
		m.insert(QChar(u'ȧ'), u"a"_q);
		m.insert(QChar(u'ẳ'), u"a"_q);
		m.insert(QChar(u'ɋ'), u"q"_q);
		m.insert(QChar(u'ṭ'), u"t"_q);
		m.insert(QChar(u'ꝸ'), u"um"_q);
		m.insert(QChar(u'ᴄ'), u"c"_q);
		m.insert(QChar(u'ẍ'), u"x"_q);
		m.insert(QChar(u'ủ'), u"u"_q);
		m.insert(QChar(u'ỉ'), u"i"_q);
		m.insert(QChar(u'ᴚ'), u"r"_q);
		m.insert(QChar(u'ś'), u"s"_q);
		m.insert(QChar(u'ꝋ'), u"o"_q);
		m.insert(QChar(u'ỹ'), u"y"_q);
		m.insert(QChar(u'ṡ'), u"s"_q);
		m.insert(QChar(u'ǌ'), u"nj"_q);
		m.insert(QChar(u'ȁ'), u"a"_q);
		m.insert(QChar(u'ẗ'), u"t"_q);
		m.insert(QChar(u'ĺ'), u"l"_q);
		m.insert(QChar(u'ž'), u"z"_q);
		m.insert(QChar(u'ᵺ'), u"th"_q);
		m.insert(QChar(u'ƌ'), u"d"_q);
		m.insert(QChar(u'ș'), u"s"_q);
		m.insert(QChar(u'š'), u"s"_q);
		m.insert(QChar(u'ᶙ'), u"u"_q);
		m.insert(QChar(u'ẽ'), u"e"_q);
		m.insert(QChar(u'ẜ'), u"s"_q);
		m.insert(QChar(u'ɇ'), u"e"_q);
		m.insert(QChar(u'ṷ'), u"u"_q);
		m.insert(QChar(u'ố'), u"o"_q);
		m.insert(QChar(u'ȿ'), u"s"_q);
		m.insert(QChar(u'ᴠ'), u"v"_q);
		m.insert(QChar(u'ꝭ'), u"is"_q);
		m.insert(QChar(u'ᴏ'), u"o"_q);
		m.insert(QChar(u'ɛ'), u"e"_q);
		m.insert(QChar(u'ǻ'), u"a"_q);
		m.insert(QChar(u'ﬄ'), u"ffl"_q);
		m.insert(QChar(u'ⱺ'), u"o"_q);
		m.insert(QChar(u'ȋ'), u"i"_q);
		m.insert(QChar(u'ᵫ'), u"ue"_q);
		m.insert(QChar(u'ȡ'), u"d"_q);
		m.insert(QChar(u'ⱬ'), u"z"_q);
		m.insert(QChar(u'ẁ'), u"w"_q);
		m.insert(QChar(u'ᶏ'), u"a"_q);
		m.insert(QChar(u'ꞇ'), u"t"_q);
		m.insert(QChar(u'ğ'), u"g"_q);
		m.insert(QChar(u'ɳ'), u"n"_q);
		m.insert(QChar(u'ʛ'), u"g"_q);
		m.insert(QChar(u'ᴜ'), u"u"_q);
		m.insert(QChar(u'ẩ'), u"a"_q);
		m.insert(QChar(u'ṅ'), u"n"_q);
		m.insert(QChar(u'ɨ'), u"i"_q);
		m.insert(QChar(u'ᴙ'), u"r"_q);
		m.insert(QChar(u'ǎ'), u"a"_q);
		m.insert(QChar(u'ſ'), u"s"_q);
		m.insert(QChar(u'ȫ'), u"o"_q);
		m.insert(QChar(u'ɿ'), u"r"_q);
		m.insert(QChar(u'ƭ'), u"t"_q);
		m.insert(QChar(u'ḯ'), u"i"_q);
		m.insert(QChar(u'ǽ'), u"ae"_q);
		m.insert(QChar(u'ⱱ'), u"v"_q);
		m.insert(QChar(u'ɶ'), u"oe"_q);
		m.insert(QChar(u'ṃ'), u"m"_q);
		m.insert(QChar(u'ż'), u"z"_q);
		m.insert(QChar(u'ĕ'), u"e"_q);
		m.insert(QChar(u'ꜻ'), u"av"_q);
		m.insert(QChar(u'ở'), u"o"_q);
		m.insert(QChar(u'ễ'), u"e"_q);
		m.insert(QChar(u'ɬ'), u"l"_q);
		m.insert(QChar(u'ị'), u"i"_q);
		m.insert(QChar(u'ᵭ'), u"d"_q);
		m.insert(QChar(u'ﬆ'), u"st"_q);
		m.insert(QChar(u'ḷ'), u"l"_q);
		m.insert(QChar(u'ŕ'), u"r"_q);
		m.insert(QChar(u'ᴕ'), u"ou"_q);
		m.insert(QChar(u'ʈ'), u"t"_q);
		m.insert(QChar(u'ā'), u"a"_q);
		m.insert(QChar(u'ḙ'), u"e"_q);
		m.insert(QChar(u'ᴑ'), u"o"_q);
		m.insert(QChar(u'ç'), u"c"_q);
		m.insert(QChar(u'ᶊ'), u"s"_q);
		m.insert(QChar(u'ặ'), u"a"_q);
		m.insert(QChar(u'ų'), u"u"_q);
		m.insert(QChar(u'ả'), u"a"_q);
		m.insert(QChar(u'ǥ'), u"g"_q);
		m.insert(QChar(u'ꝁ'), u"k"_q);
		m.insert(QChar(u'ẕ'), u"z"_q);
		m.insert(QChar(u'ŝ'), u"s"_q);
		m.insert(QChar(u'ḕ'), u"e"_q);
		m.insert(QChar(u'ɠ'), u"g"_q);
		m.insert(QChar(u'ꝉ'), u"l"_q);
		m.insert(QChar(u'ꝼ'), u"f"_q);
		m.insert(QChar(u'ᶍ'), u"x"_q);
		m.insert(QChar(u'ǒ'), u"o"_q);
		m.insert(QChar(u'ę'), u"e"_q);
		m.insert(QChar(u'ổ'), u"o"_q);
		m.insert(QChar(u'ƫ'), u"t"_q);
		m.insert(QChar(u'ǫ'), u"o"_q);
		// m.insert(QChar(u'i̇'), u"i"_q);
		m.insert(QChar(u'ṇ'), u"n"_q);
		m.insert(QChar(u'ć'), u"c"_q);
		m.insert(QChar(u'ᵷ'), u"g"_q);
		m.insert(QChar(u'ẅ'), u"w"_q);
		m.insert(QChar(u'ḑ'), u"d"_q);
		m.insert(QChar(u'ḹ'), u"l"_q);
		m.insert(QChar(u'œ'), u"oe"_q);
		m.insert(QChar(u'ᵳ'), u"r"_q);
		m.insert(QChar(u'ļ'), u"l"_q);
		m.insert(QChar(u'ȑ'), u"r"_q);
		m.insert(QChar(u'ȭ'), u"o"_q);
		m.insert(QChar(u'ᵰ'), u"n"_q);
		m.insert(QChar(u'ᴁ'), u"ae"_q);
		m.insert(QChar(u'ŀ'), u"l"_q);
		m.insert(QChar(u'ä'), u"a"_q);
		m.insert(QChar(u'ƥ'), u"p"_q);
		m.insert(QChar(u'ỏ'), u"o"_q);
		m.insert(QChar(u'į'), u"i"_q);
		m.insert(QChar(u'ȓ'), u"r"_q);
		m.insert(QChar(u'ǆ'), u"dz"_q);
		m.insert(QChar(u'ḡ'), u"g"_q);
		m.insert(QChar(u'ṻ'), u"u"_q);
		m.insert(QChar(u'ō'), u"o"_q);
		m.insert(QChar(u'ľ'), u"l"_q);
		m.insert(QChar(u'ẃ'), u"w"_q);
		m.insert(QChar(u'ț'), u"t"_q);
		m.insert(QChar(u'ń'), u"n"_q);
		m.insert(QChar(u'ɍ'), u"r"_q);
		m.insert(QChar(u'ȃ'), u"a"_q);
		m.insert(QChar(u'ü'), u"u"_q);
		m.insert(QChar(u'ꞁ'), u"l"_q);
		m.insert(QChar(u'ᴐ'), u"o"_q);
		m.insert(QChar(u'ớ'), u"o"_q);
		m.insert(QChar(u'ᴃ'), u"b"_q);
		m.insert(QChar(u'ɹ'), u"r"_q);
		m.insert(QChar(u'ᵲ'), u"r"_q);
		m.insert(QChar(u'ʏ'), u"y"_q);
		m.insert(QChar(u'ᵮ'), u"f"_q);
		m.insert(QChar(u'ⱨ'), u"h"_q);
		m.insert(QChar(u'ŏ'), u"o"_q);
		m.insert(QChar(u'ú'), u"u"_q);
		m.insert(QChar(u'ṛ'), u"r"_q);
		m.insert(QChar(u'ʮ'), u"h"_q);
		m.insert(QChar(u'ó'), u"o"_q);
		m.insert(QChar(u'ů'), u"u"_q);
		m.insert(QChar(u'ỡ'), u"o"_q);
		m.insert(QChar(u'ṕ'), u"p"_q);
		m.insert(QChar(u'ᶖ'), u"i"_q);
		m.insert(QChar(u'ự'), u"u"_q);
		m.insert(QChar(u'ã'), u"a"_q);
		m.insert(QChar(u'ᵢ'), u"i"_q);
		m.insert(QChar(u'ṱ'), u"t"_q);
		m.insert(QChar(u'ể'), u"e"_q);
		m.insert(QChar(u'ử'), u"u"_q);
		m.insert(QChar(u'í'), u"i"_q);
		m.insert(QChar(u'ɔ'), u"o"_q);
		m.insert(QChar(u'ɺ'), u"r"_q);
		m.insert(QChar(u'ɢ'), u"g"_q);
		m.insert(QChar(u'ř'), u"r"_q);
		m.insert(QChar(u'ẖ'), u"h"_q);
		m.insert(QChar(u'ű'), u"u"_q);
		m.insert(QChar(u'ȍ'), u"o"_q);
		m.insert(QChar(u'ḻ'), u"l"_q);
		m.insert(QChar(u'ḣ'), u"h"_q);
		m.insert(QChar(u'ȶ'), u"t"_q);
		m.insert(QChar(u'ņ'), u"n"_q);
		m.insert(QChar(u'ᶒ'), u"e"_q);
		m.insert(QChar(u'ì'), u"i"_q);
		m.insert(QChar(u'ẉ'), u"w"_q);
		m.insert(QChar(u'ē'), u"e"_q);
		m.insert(QChar(u'ᴇ'), u"e"_q);
		m.insert(QChar(u'ł'), u"l"_q);
		m.insert(QChar(u'ộ'), u"o"_q);
		m.insert(QChar(u'ɭ'), u"l"_q);
		m.insert(QChar(u'ẏ'), u"y"_q);
		m.insert(QChar(u'ᴊ'), u"j"_q);
		m.insert(QChar(u'ḱ'), u"k"_q);
		m.insert(QChar(u'ṿ'), u"v"_q);
		m.insert(QChar(u'ȩ'), u"e"_q);
		m.insert(QChar(u'â'), u"a"_q);
		m.insert(QChar(u'ş'), u"s"_q);
		m.insert(QChar(u'ŗ'), u"r"_q);
		m.insert(QChar(u'ʋ'), u"v"_q);
		m.insert(QChar(u'ₐ'), u"a"_q);
		m.insert(QChar(u'ↄ'), u"c"_q);
		m.insert(QChar(u'ᶓ'), u"e"_q);
		m.insert(QChar(u'ɰ'), u"m"_q);
		m.insert(QChar(u'ᴡ'), u"w"_q);
		m.insert(QChar(u'ȏ'), u"o"_q);
		m.insert(QChar(u'č'), u"c"_q);
		m.insert(QChar(u'ǵ'), u"g"_q);
		m.insert(QChar(u'ĉ'), u"c"_q);
		m.insert(QChar(u'ᶗ'), u"o"_q);
		m.insert(QChar(u'ꝃ'), u"k"_q);
		m.insert(QChar(u'ꝙ'), u"q"_q);
		m.insert(QChar(u'ṑ'), u"o"_q);
		m.insert(QChar(u'ꜱ'), u"s"_q);
		m.insert(QChar(u'ṓ'), u"o"_q);
		m.insert(QChar(u'ȟ'), u"h"_q);
		m.insert(QChar(u'ő'), u"o"_q);
		m.insert(QChar(u'ꜩ'), u"tz"_q);
		m.insert(QChar(u'ẻ'), u"e"_q);
		m.insert(QChar(u'і'), u"i"_q);
		m.insert(QChar(u'ї'), u"i"_q);
		return m;
	}();

	static const auto ruMap = [] {
		auto m = QHash<QChar, QString>();
		m.reserve(33);
		m.insert(QChar(u'а'), u"a"_q);
		m.insert(QChar(u'б'), u"b"_q);
		m.insert(QChar(u'в'), u"v"_q);
		m.insert(QChar(u'г'), u"g"_q);
		m.insert(QChar(u'д'), u"d"_q);
		m.insert(QChar(u'е'), u"e"_q);
		m.insert(QChar(u'ё'), u"yo"_q);
		m.insert(QChar(u'ж'), u"zh"_q);
		m.insert(QChar(u'з'), u"z"_q);
		m.insert(QChar(u'и'), u"i"_q);
		m.insert(QChar(u'й'), u"i"_q);
		m.insert(QChar(u'к'), u"k"_q);
		m.insert(QChar(u'л'), u"l"_q);
		m.insert(QChar(u'м'), u"m"_q);
		m.insert(QChar(u'н'), u"n"_q);
		m.insert(QChar(u'о'), u"o"_q);
		m.insert(QChar(u'п'), u"p"_q);
		m.insert(QChar(u'р'), u"r"_q);
		m.insert(QChar(u'с'), u"s"_q);
		m.insert(QChar(u'т'), u"t"_q);
		m.insert(QChar(u'у'), u"u"_q);
		m.insert(QChar(u'ф'), u"f"_q);
		m.insert(QChar(u'х'), u"h"_q);
		m.insert(QChar(u'ц'), u"ts"_q);
		m.insert(QChar(u'ч'), u"ch"_q);
		m.insert(QChar(u'ш'), u"sh"_q);
		m.insert(QChar(u'щ'), u"sch"_q);
		m.insert(QChar(u'ы'), u"i"_q);
		m.insert(QChar(u'ь'), u""_q);
		m.insert(QChar(u'ъ'), u""_q);
		m.insert(QChar(u'э'), u"e"_q);
		m.insert(QChar(u'ю'), u"yu"_q);
		m.insert(QChar(u'я'), u"ya"_q);
		return m;
	}();

	if (s.isEmpty()) {
		return s;
	}

	auto out = QString();
	out.reserve(s.size() * 2);

	for (const auto ch : s) {
		const auto tr = trMap.constFind(ch);
		if (tr != trMap.cend()) {
			out += *tr;
			continue;
		}
		const auto ru = ruMap.constFind(ch);
		if (ru != ruMap.cend()) {
			out += *ru;
			continue;
		}
		out += ch;
	}

	return out;
}

QStringList SplitArtists(const QString &artists) {
	static const auto splitter = QRegularExpression(
		uR"((?i)\s*(?:,|&|\bfeat\b\.?|\bft\b\.?)\s*)"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	auto list = artists.split(splitter, Qt::SkipEmptyParts);
	for (auto &e : list) {
		e = e.trimmed();
	}
	list.removeIf([](const QString &e) { return e.isEmpty(); });
	return list;
}

bool HasCommonArtist(
		const QStringList &baseArtists,
		const QString &itunesArtists) {
	if (itunesArtists.trimmed().isEmpty()) {
		return false;
	}
	const auto itunesList = SplitArtists(itunesArtists);
	for (const auto &base : baseArtists) {
		const auto baseLower = base.toLower();
		const auto baseTranslit = TranslitSafe(baseLower);
		for (const auto &itunes : itunesList) {
			const auto itunesLower = itunes.toLower();
			if (itunesLower == baseLower
				|| itunesLower == baseTranslit
				|| TranslitSafe(itunesLower) == baseLower) {
				return true;
			}
		}
	}
	return false;
}

ReplyPtr ExecWithTimeout(
		QNetworkAccessManager &nam,
		const QNetworkRequest &req,
		int timeoutMs) {
	const auto reply = nam.get(req);
	auto loop = QEventLoop();
	auto timer = QTimer();
	timer.setSingleShot(true);
	QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		&loop,
		&QEventLoop::quit);
	timer.start(timeoutMs);
	loop.exec();
	if (timer.isActive()) {
		timer.stop();
	} else {
		reply->abort();
	}
	return ReplyPtr(reply, [](QNetworkReply *r) {
		if (r) {
			r->deleteLater();
		}
	});
}

QByteArray GetBytesWithTimeout(const QUrl &url, int timeoutMs) {
	auto nam = QNetworkAccessManager();
	auto req = QNetworkRequest(url);
	req.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	const auto reply = ExecWithTimeout(nam, req, timeoutMs);
	if (!reply || reply->error() != QNetworkReply::NoError) {
		return {};
	}
	return reply->readAll();
}

std::optional<QList<ItunesTrack>> ParseTracks(const QByteArray &json) {
	const auto doc = QJsonDocument::fromJson(json);
	if (!doc.isObject()) {
		return std::nullopt;
	}
	const auto value = doc.object().value(u"results"_q);
	if (!value.isArray()) {
		return std::nullopt;
	}
	const auto results = value.toArray();
	auto out = QList<ItunesTrack>();
	out.reserve(results.size());
	for (const auto &v : results) {
		const auto o = v.toObject();
		const auto t = ItunesTrack{
			.trackName = o.value(u"trackName"_q).toString(),
			.artistName = o.value(u"artistName"_q).toString(),
			.collectionName = o.value(u"collectionName"_q).toString(),
			.artworkUrl100 = o.value(u"artworkUrl100"_q).toString(),
		};
		out.push_back(t);

		DEBUG_LOG(("parsed track: %1 - %2 [%3] (art: %4 )").arg(
			t.artistName,
			t.trackName,
			t.collectionName,
			t.artworkUrl100));
	}
	return out;
}

QString PickArtworkUrl(
		const QList<ItunesTrack> &tracks,
		const QString &targetTitle,
		const QStringList &baseArtists) {
	if (tracks.isEmpty()) {
		return {};
	}
	for (const auto &t : tracks) {
		if (!t.trackName.compare(targetTitle, Qt::CaseInsensitive)
			&& HasCommonArtist(baseArtists, t.artistName)) {
			return t.artworkUrl100;
		}
	}
	return tracks.first().artworkUrl100;
}

QUrl BuildItunesUrl(const QString &performer, const QString &title) {
	auto url = QUrl(u"https://itunes.apple.com/search"_q);
	auto query = QUrlQuery();
	query.addQueryItem(u"term"_q, title + u" - "_q + performer);
	query.addQueryItem(u"entity"_q, u"song"_q);
	query.addQueryItem(u"limit"_q, u"5"_q);
	url.setQuery(query);
	return url;
}

QString UpgradeArtworkSize(QString url, int sizeHint) {
	if (url.isEmpty()) {
		return url;
	}
	url.replace(
		u"100x100"_q,
		(sizeHint >= 600) ? u"600x600"_q : u"300x300"_q);
	return url;
}

QList<ItunesTrack> FetchTracks(
		const QString &performer,
		const QString &title,
		const QString &key,
		int timeoutMs) {
	{
		const auto lock = std::lock_guard(CacheMutex());
		if (const auto entry = TracksCache().object(key)) {
			return entry->tracks;
		}
	}
	const auto json = GetBytesWithTimeout(
		BuildItunesUrl(performer, title),
		timeoutMs);
	if (json.isEmpty()) {
		return {};
	}
	auto tracks = ParseTracks(json);
	if (!tracks) {
		return {};
	}
	const auto lock = std::lock_guard(CacheMutex());
	TracksCache().insert(key, new TracksEntry{ *tracks });
	return std::move(*tracks);
}

} // namespace

QPixmap FetchCover(
		const QString &performer,
		const QString &title,
		int sizeHintPx,
		int timeoutMs) {
	const auto perf = performer.trimmed();
	const auto titl = title.trimmed();
	if (perf.isEmpty() && titl.isEmpty()) {
		return {};
	}

	const auto key = perf + u" - "_q + titl;
	{
		const auto lock = std::lock_guard(CacheMutex());
		if (const auto entry = Cache().object(key)) {
			return entry->pix;
		}
	}

	const auto tracks = FetchTracks(perf, titl, key, timeoutMs);
	if (tracks.isEmpty()) {
		return {};
	}

	const auto baseArtists = SplitArtists(perf);
	const auto artwork = UpgradeArtworkSize(
		PickArtworkUrl(tracks, titl, baseArtists),
		sizeHintPx);
	if (artwork.isEmpty()) {
		return {};
	}

	const auto imgBytes = GetBytesWithTimeout(QUrl(artwork), timeoutMs);
	if (imgBytes.isEmpty()) {
		return {};
	}

	const auto img = QImage::fromData(imgBytes);
	if (img.isNull()) {
		return {};
	}
	const auto pix = QPixmap::fromImage(img);

	const auto lock = std::lock_guard(CacheMutex());
	Cache().insert(key, new CacheEntry{ pix });
	return pix;
}

} // namespace Ayu::Ui::Itunes
