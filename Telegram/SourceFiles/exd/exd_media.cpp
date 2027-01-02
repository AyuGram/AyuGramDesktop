// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#include "exd/exd_media.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
} // extern "C"

namespace Exd::MediaFiles {
namespace {

constexpr auto kMaxBytes = 512 * 1024 * 1024;

struct Input {
	~Input() {
		if (context) {
			avformat_close_input(&context);
		}
	}

	[[nodiscard]] bool open(const QString &path) {
		const auto name = path.toUtf8();
		return avformat_open_input(
			&context,
			name.constData(),
			nullptr,
			nullptr) >= 0
			&& avformat_find_stream_info(context, nullptr) >= 0;
	}

	AVFormatContext *context = nullptr;
};

constexpr auto kMicroseconds = AVRational{ 1, 1000000 };

} // namespace

QByteArray ReadPackets(const QString &path) {
	auto input = Input();
	if (!input.open(path)) {
		return QByteArray();
	}
	auto streams = QJsonArray();
	for (auto i = 0; i != int(input.context->nb_streams); ++i) {
		const auto stream = input.context->streams[i];
		const auto codec = stream->codecpar;
		streams.push_back(QJsonObject{
			{ u"index"_q, i },
			{ u"kind"_q, (codec->codec_type == AVMEDIA_TYPE_VIDEO)
				? u"video"_q
				: (codec->codec_type == AVMEDIA_TYPE_AUDIO)
				? u"audio"_q
				: u"other"_q },
			{ u"codec"_q, QString::fromUtf8(avcodec_get_name(codec->codec_id)) },
			{ u"width"_q, codec->width },
			{ u"height"_q, codec->height },
			{ u"rate"_q, codec->sample_rate },
			{ u"channels"_q, codec->ch_layout.nb_channels },
			{ u"bitrate"_q, double(codec->bit_rate) },
			{ u"duration"_q, (stream->duration != AV_NOPTS_VALUE)
				? double(av_rescale_q(
					stream->duration,
					stream->time_base,
					kMicroseconds))
				: double(input.context->duration) },
			{ u"extra"_q, QString::fromLatin1(QByteArray(
				reinterpret_cast<const char*>(codec->extradata),
				codec->extradata_size).toBase64()) },
		});
	}
	auto packets = QJsonArray();
	auto data = QByteArray();
	const auto packet = av_packet_alloc();
	const auto guard = gsl::finally([&] {
		auto copy = packet;
		av_packet_free(&copy);
	});
	while (av_read_frame(input.context, packet) >= 0) {
		const auto stream = input.context->streams[packet->stream_index];
		const auto stamp = [&](int64 value) {
			return (value == AV_NOPTS_VALUE)
				? 0.
				: double(av_rescale_q(
					value,
					stream->time_base,
					kMicroseconds));
		};
		packets.push_back(QJsonArray{
			packet->stream_index,
			stamp((packet->pts == AV_NOPTS_VALUE) ? packet->dts : packet->pts),
			stamp(packet->dts),
			(packet->flags & AV_PKT_FLAG_KEY) ? 1 : 0,
			int(data.size()),
			packet->size,
		});
		data.append(
			reinterpret_cast<const char*>(packet->data),
			packet->size);
		av_packet_unref(packet);
		if (data.size() > kMaxBytes) {
			return QByteArray();
		}
	}
	const auto header = QJsonDocument(QJsonObject{
		{ u"streams"_q, streams },
		{ u"packets"_q, packets },
	}).toJson(QJsonDocument::Compact);
	const auto size = uint32(header.size());
	auto result = QByteArray(reinterpret_cast<const char*>(&size), 4);
	return result + header + data;
}

QString WritePackets(
		const QString &path,
		const QByteArray &description,
		const QByteArray &data) {
	const auto parsed = QJsonDocument::fromJson(description).object();
	const auto name = path.toUtf8();
	auto output = (AVFormatContext*)(nullptr);
	const auto format = parsed.value(u"format"_q).toString().toUtf8();
	avformat_alloc_output_context2(
		&output,
		nullptr,
		format.constData(),
		name.constData());
	if (!output) {
		return u"unsupported container"_q;
	}
	const auto guard = gsl::finally([&] {
		if (output->pb) {
			avio_closep(&output->pb);
		}
		avformat_free_context(output);
	});
	for (const auto &value : parsed.value(u"streams"_q).toArray()) {
		const auto info = value.toObject();
		const auto stream = avformat_new_stream(output, nullptr);
		const auto codec = stream->codecpar;
		const auto descriptor = avcodec_descriptor_get_by_name(
			info.value(u"codec"_q).toString().toUtf8().constData());
		if (!descriptor) {
			return u"unknown codec"_q;
		}
		codec->codec_id = descriptor->id;
		codec->codec_type = descriptor->type;
		codec->width = info.value(u"width"_q).toInt();
		codec->height = info.value(u"height"_q).toInt();
		codec->sample_rate = info.value(u"rate"_q).toInt();
		codec->bit_rate = info.value(u"bitrate"_q).toInteger();
		codec->frame_size = (codec->codec_id == AV_CODEC_ID_AAC) ? 1024 : 0;
		if (codec->codec_type == AVMEDIA_TYPE_AUDIO) {
			av_channel_layout_default(
				&codec->ch_layout,
				std::max(info.value(u"channels"_q).toInt(), 1));
		}
		const auto extra = QByteArray::fromBase64(
			info.value(u"extra"_q).toString().toLatin1());
		if (!extra.isEmpty()) {
			codec->extradata = static_cast<uint8_t*>(av_mallocz(
				extra.size() + AV_INPUT_BUFFER_PADDING_SIZE));
			memcpy(codec->extradata, extra.constData(), extra.size());
			codec->extradata_size = int(extra.size());
		}
		stream->time_base = kMicroseconds;
		if (const auto angle = parsed.value(u"rotation"_q).toInt()) {
			av_dict_set_int(&stream->metadata, "rotate", angle, 0);
		}
	}
	if (avio_open(&output->pb, name.constData(), AVIO_FLAG_WRITE) < 0) {
		return u"cannot write the file"_q;
	} else if (avformat_write_header(output, nullptr) < 0) {
		return u"the container does not accept these tracks"_q;
	}
	const auto packet = av_packet_alloc();
	const auto free = gsl::finally([&] {
		auto copy = packet;
		av_packet_free(&copy);
	});
	for (const auto &value : parsed.value(u"packets"_q).toArray()) {
		const auto row = value.toArray();
		const auto index = row.at(0).toInt();
		const auto offset = row.at(4).toInteger();
		const auto size = row.at(5).toInt();
		if (index < 0
			|| index >= int(output->nb_streams)
			|| offset < 0
			|| size <= 0
			|| offset + size > data.size()
			|| av_new_packet(packet, size) < 0) {
			return u"wrong sample"_q;
		}
		memcpy(packet->data, data.constData() + offset, size);
		const auto stream = output->streams[index];
		packet->stream_index = index;
		packet->pts = av_rescale_q(
			row.at(1).toInteger(),
			kMicroseconds,
			stream->time_base);
		packet->dts = std::min(packet->pts, av_rescale_q(
			row.at(2).toInteger(),
			kMicroseconds,
			stream->time_base));
		packet->flags = row.at(3).toInt() ? AV_PKT_FLAG_KEY : 0;
		if (av_interleaved_write_frame(output, packet) < 0) {
			return u"cannot write a sample"_q;
		}
	}
	return (av_write_trailer(output) < 0)
		? u"cannot finish the file"_q
		: QString();
}

} // namespace Exd::MediaFiles
