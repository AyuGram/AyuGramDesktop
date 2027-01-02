import exd_hook_sites as S
SAMPLE = dict(dialog_id=501, user_id=501, default='orig', url='https://t.me/ann_lee/5', internal=True, tag='#a', data='6162', text='Go',
              result_id='r1', query_id='9', bot_id=7, state='established', first=True, last=True, create=True, send=False,
              action='delete', forum=True, filter_id=3, title='F', count=2, hash='h', reactions=[{'emoji': 'x', 'count': 2, 'index': 0},
              {'paid': True, 'count': 1, 'index': 1}], document_id=11, option=3, sessions=[{'hash': 1, 'app': 'A', 'index': 0}, {'hash': 2, 'app': 'B', 'index': 1}],
              query='hi', chat=object(), sheet=object(), fragment=type('F', (), {})(), values=[1, 0, []], messages=[1], config={'a': True, 'b': 2, 'c': 'x'}, buttons=[{'text': 'Photo', 'kind': 'photo'}, {'text': 'Bot', 'bot_id': 7}], link='tg://settings/x', open=False, path='C:/a.plugin', plugin='probe', key='k', value=1, phone='10000000000', date=1766000000,
              message={'id': 7, 'dialog_id': 501, 'text': 'hello', 'from_id': 501})
SPECIAL = {'author_badge:': {'default': '5'}, 'author_verified:': {'default': '5'}, 'topic_visible:': {'default': True, 'dialog_id': -31, 'topic_id': 4}, 'avatar_menu:': {'sender_id': 5}, 'avatar_menu:didLongPressChannelAvatar': {'sender_id': -31}, 'message_time:': {'default': '12:30'}, 'profile_color:ChatObject': {'dialog_id': -12}, 'dialog_action:blockPeer': {'action': 'block'},
           'link_open:handleProxyIntent': {'url': 'tg://proxy?server=a&port=1'}, 'phone_format:': {}, 'round_limit:': {'default': 60000},
           'stars_balance:': {'default': 5}, 'profile_color:': {'default': 3}, 'sticker_favorite:': {'default': False}, 'summarizable:': {'default': True},
           'feed_ads:': {'default': True}, 'ai_button:': {'default': True}, 'forum_tabs:': {'default': False, 'dialog_id': -31}, 'select_limit:': {'default': False},
           'bot_verify:': {'default': True}, 'profile_collectible:': {'default': True}, 'service_visible:': {'default': True}, 'plugin_file:': {'default': True},
           'emoji_status:': {'default': 1}, 'emoji_status:DialogObject': {'default': 1}, 'user_premium:': {'default': True}, 'forward_allowed:': {'default': True}, 'share_button:': {'default': True}, 'dialog_action:pinDialog': {'action': 'pin'}, 'chat_empty:': {'default': True}, 'stories_bar:': {'default': True}, 'settings_row_menu:onLongClick': {'exd': False, 'plugin': True}, 'settings_row_menu:showCopyLinkOptions': {'exd': True}, 'reactions:': {'default': [{'index': 0, 'count': 2}, {'index': 1, 'count': 1}]}, 'sessions_rows:': {'default': [0, 1]}}
def sample(site, hook):
    data = dict(SAMPLE, site=site)
    for key, extra in SPECIAL.items():
        a, _, b = key.partition(':')
        if a == site and (not b or b in (hook.cls, hook.method)): data.update(extra)
    return data

def samples():
    for site, hooks in S.SITES.items():
        for hook in hooks: yield site, hook, sample(site, hook)
