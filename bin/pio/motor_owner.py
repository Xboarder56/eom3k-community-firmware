Import("env")

# Every build, the native tests too: only src/system/motor_output.c writes the motor
# (tools/motor_owner_check.py). Plain Python, well under a second.

import os
import sys

tools_dir = os.path.join(env.subst("$PROJECT_DIR"), "tools")
sys.path.insert(0, tools_dir)
try:
    import motor_owner_check
finally:
    sys.path.remove(tools_dir)

offences = motor_owner_check.check(env.subst("$PROJECT_DIR"))
for line in offences:
    sys.stderr.write("Error: %s\n" % line)
if offences:
    env.Exit(1)
