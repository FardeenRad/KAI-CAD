"""Plays the part of Claude Code, so that the chat can be tested without an account."""
import json
import sys
import time

TASKS = '''Good. I wrote the steps. Press the glowing button.

```kicad-tasks
{"tasks":[
{"id":"open","title":"Open the Schematic Editor","button":"schematic","check":{"type":"window","window":"schematic"}},
{"id":"r5","title":"Place R5, 47k","help":"The grid resistor.","button":"place_symbol","check":{"type":"symbol","ref":"R5","value":"47k"}},
{"id":"erc","title":"Run the rules check","button":"erc","check":{"type":"erc"}}
]}
```
'''

ANSWER = '''I suggest the **LM2596S-5**. It gives a fixed 5 V and up to 3 A.

| What | Formula | Result |
|---|---|---|
| Duty | 5 / 24 | 0.208 |

Press **Proceed** to start.
'''


def out( message ):
    print( json.dumps( message ), flush=True )


sys.stdin.reconfigure( encoding="utf-8" )

if sys.argv[1:3] == ["auth", "status"]:
    out( { "loggedIn": True } )
    sys.exit( 0 )

text = TASKS if "Proceed" in sys.stdin.read().split( "</kicad>" )[-1] else ANSWER

out( { "type": "system", "subtype": "init", "session_id": "s1" } )

for start in range( 0, len( text ), 12 ):
    out( { "type": "stream_event", "session_id": "s1", "parent_tool_use_id": None,
           "event": { "type": "content_block_delta", "index": 0,
                      "delta": { "type": "text_delta", "text": text[start:start + 12] } } } )
    time.sleep( 0.01 )

out( { "type": "result", "subtype": "success", "is_error": False, "result": text,
       "session_id": "s1" } )
