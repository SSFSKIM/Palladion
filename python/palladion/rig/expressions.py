"""What a face says of its features when it is happy, sad, afraid: one table for every kind of face, drawn or solid."""

from __future__ import annotations

#: Expressions, for `Controls.pose`: what each says of the features.
EXPRESSIONS: dict[str, dict] = {
    "calm": {"brows": "rest", "eyes": "rest", "mouth": "rest"},
    "content": {"brows": {"glad": .4}, "eyes": {"smile": .5}, "mouth": "smile"},
    "happy": {"brows": "glad", "eyes": {"smile": .7}, "mouth": "grin"},
    "laughing": {"brows": {"glad": 1.1}, "eyes": "glad", "mouth": "laugh"},
    "sad": {"brows": "sad", "eyes": "sad", "mouth": "frown"},
    "angry": {"brows": "angry", "eyes": "angry", "mouth": "snarl"},
    "surprised": {"brows": "up", "eyes": "wide", "mouth": "oh"},
    "afraid": {"brows": "afraid", "eyes": "wide", "mouth": "wail"},
    "suspicious": {"right brow": "low", "left brow": {"up": .75}, "eyes": "narrow", "mouth": "smirk"},
    "sleepy": {"brows": "lazy", "eyes": "low", "mouth": "yawn"},
    "determined": {"brows": {"low": .8}, "eyes": {"angry": .5}, "mouth": "press"},
    "excited": {"brows": "up", "eyes": {"wide": .8}, "mouth": {"laugh": .85}},
    "tender": {"brows": {"sad": .45}, "eyes": {"smile": .6, "low": .2}, "mouth": {"smile": .8}},
    "proud": {"brows": {"lazy": .7}, "eyes": {"low": .55}, "mouth": "smile"},
    "mischievous": {"right brow": {"angry": .7}, "left brow": {"up": .5}, "eyes": {"smile": .7, "narrow": .35}, "mouth": "sly"},
    "winking": {"right brow": {"up": .5}, "left brow": {"low": .4}, "right eye": {"smile": .4}, "left eye": "glad", "mouth": {"grin": .75}},
    "shy": {"brows": {"sad": .6}, "eyes": {"low": .45}, "mouth": {"smile": .5}},
    "bored": {"brows": {"low": .25}, "eyes": {"low": .85}, "mouth": {"press": .5, "frown": .3}},
    "confused": {"right brow": {"sad": .7}, "left brow": {"up": .7}, "eyes": {"wide": .15}, "mouth": {"smirk": .7}},
    "worried": {"brows": {"afraid": .75}, "eyes": {"wide": .3}, "mouth": {"frown": .6}},
    "sulking": {"brows": {"angry": .6}, "eyes": {"narrow": .5}, "mouth": "pout"},
    "disgusted": {"brows": {"angry": .6, "low": .3}, "right eye": {"narrow": .9}, "left eye": {"narrow": .55, "smile": .8}, "mouth": "sneer"},
    "in pain": {"brows": {"angry": .45, "sad": .45}, "eyes": "shut", "mouth": "snarl"},
    "crying": {"brows": {"sad": 1.1}, "eyes": "shut", "mouth": {"wail": .85}},
    "amazed": {"brows": {"up": .9}, "eyes": {"wide": .7}, "mouth": {"oh": .5, "grin": .35}},
    # Of somebody who thinks, and feels two things at once.
    "curious": {"right brow": {"up": .6}, "left brow": {"up": .25}, "eyes": {"wide": .25}, "mouth": {"smile": .2}},
    "thinking": {"brows": {"low": .45}, "eyes": {"narrow": .35}, "mouth": {"press": .5, "frown": .15}},
    "doubtful": {"right brow": {"low": .5}, "left brow": {"up": .6}, "eyes": {"narrow": .4}, "mouth": {"press": .35, "frown": .35}},
    "hopeful": {"brows": {"afraid": .45}, "eyes": {"wide": .35}, "mouth": {"smile": .3}},
    "awed": {"brows": {"up": .5, "afraid": .35}, "eyes": {"wide": .6}, "mouth": {"oh": .3}},
    "moved": {"brows": {"sad": .75}, "eyes": {"wide": .1, "smile": .3}, "mouth": {"smile": .45, "press": .3}},
    "relieved": {"brows": {"sad": .35}, "eyes": {"low": .35, "smile": .2}, "mouth": {"smile": .6}},
    # Somebody who isn't there: entranced, stunned, far off in thought.
    "dazed": {"brows": {"lazy": .25}, "eyes": {"low": .30}, "mouth": {"oh": .10}},
}

__all__ = ["EXPRESSIONS"]
