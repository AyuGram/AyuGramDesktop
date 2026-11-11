// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

[[nodiscard]] QString IDString(not_null<PeerData*> peer);
[[nodiscard]] QString IDString(MsgId topicRootId);

[[nodiscard]] rpl::producer<TextWithEntities> IDValue(
	not_null<PeerData*> peer);
[[nodiscard]] rpl::producer<TextWithEntities> IDValue(MsgId topicRootId);
