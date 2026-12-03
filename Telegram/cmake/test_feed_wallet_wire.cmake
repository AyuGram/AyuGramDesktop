add_executable(test_feed_wallet_wire)
init_non_host_target(test_feed_wallet_wire "(tests)")

target_precompile_headers(test_feed_wallet_wire PRIVATE ${src_loc}/logs.h)
nice_target_sources(test_feed_wallet_wire ${src_loc}
PRIVATE
    api/api_peer_settings_requests.cpp
    api/api_read_metric.cpp
    api/api_spam_recovery.cpp
    data/data_gift_resale_filter.cpp
    data/data_gift_resale_request.cpp
    data/data_news_feed.cpp
    data/data_star_gift_ribbon.cpp
    mtproto/details/mtproto_dump_to_text.cpp
    tests/test_feed_wallet_wire.cpp
)
target_link_libraries(test_feed_wallet_wire
PRIVATE
    tdesktop::td_scheme
    desktop-app::lib_ui
    desktop-app::external_zlib
)
set_target_properties(test_feed_wallet_wire PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_feed_wallet_wire
)

add_executable(test_news_feed_pages)
init_non_host_target(test_news_feed_pages "(tests)")
target_precompile_headers(test_news_feed_pages PRIVATE ${src_loc}/logs.h <scheme.h>)
nice_target_sources(test_news_feed_pages ${src_loc}
PRIVATE
    api/api_news_feed_cache.cpp
    data/data_news_feed.cpp
    data/data_peer_id.cpp
    data/data_news_feed_posts.cpp
    mtproto/details/mtproto_dump_to_text.cpp
    tests/test_news_feed_pages.cpp
)
target_include_directories(test_news_feed_pages PRIVATE ${src_loc})
target_link_libraries(test_news_feed_pages PRIVATE
    tdesktop::td_scheme
    desktop-app::lib_ui
    desktop-app::external_zlib
)
set_target_properties(test_news_feed_pages PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_news_feed_pages
)

add_executable(test_wallet_staking)
init_non_host_target(test_wallet_staking "(tests)")
nice_target_sources(test_wallet_staking ${src_loc}
PRIVATE
    tests/test_wallet_staking.cpp
    wallet/wallet_staking.cpp
)
target_include_directories(test_wallet_staking PRIVATE ${src_loc})
target_link_libraries(test_wallet_staking PRIVATE desktop-app::lib_base)
set_target_properties(test_wallet_staking PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_wallet_staking
)

add_executable(test_stars_lot_purchase)
init_non_host_target(test_stars_lot_purchase "(tests)")
target_precompile_headers(test_stars_lot_purchase PRIVATE
    ${src_loc}/logs.h
    <scheme.h>
    <crl/crl_time.h>
    <rpl/producer.h>
    <QtGui/QColor>
    <QtCore/QIODevice>
    <range/v3/algorithm/any_of.hpp>
)
nice_target_sources(test_stars_lot_purchase ${src_loc}
PRIVATE
    boxes/star_gift_stars_lot_flow.cpp
    storage/serialize_common.cpp
    tests/test_stars_lot_purchase.cpp
    wallet/wallet_address.cpp
    wallet/wallet_served_operation.cpp
    wallet/wallet_transfer_store.cpp
)
target_link_libraries(test_stars_lot_purchase PRIVATE
    tdesktop::td_scheme
    desktop-app::lib_ui
    desktop-app::external_wallet_engine
)
set_target_properties(test_stars_lot_purchase PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD TRUE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test_stars_lot_purchase
)
