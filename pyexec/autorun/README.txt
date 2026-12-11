bs_autorun - resident payloads
==============================

cmd.py runs once per game launch, so anything registered there is a one-shot.
bs_autorun lives inside the interpreter and drives the scripts in this folder
from two protected StoryTick entries.

Drop a .py file in a bucket, save it, and the bridge reloads cmd.py on the next
poll; from then on the file runs at the bucket's trigger.


Buckets
-------

  on_login/   once per avatar, after the client is fully in
  on_hall/    once per hall scene
  on_match/   once per battle scene
  on_tick/    once per scene, then ticked every TICK_PERIOD

"Once per scene" means once per (spaceno, space object, game_logic object), so
leaving and re-entering the same map runs the script again.

Files are executed in name order; prefix with 10_, 20_ to control it. Files
whose name starts with _ are ignored (park them as _old.py).


What a script gets
------------------

Top-level code runs on the trigger. Two optional hooks:

  def tick(run):   every TICK_PERIOD while the same scene stays live
  def stop(run):   when the scene ends, on reload, or on bs_autorun.stop()

All three receive RUN:

  RUN['bucket']   'on_login' | 'on_hall' | 'on_match' | 'on_tick'
  RUN['script']   file name
  RUN['path']     absolute path
  RUN['key']      trigger key
  RUN['genv']     builtins.genv
  RUN['space']    genv.space
  RUN['avatar']   genv.avatar
  RUN['log']      RUN['log']('fmt', *args) -> ipc/autorun.log
  RUN['state']    dict that persists for this path, across scenes and reloads
  RUN['autorun']  the bs_autorun module (status(), trigger(), write_text())
  RUN['now']      time.time()

Runs once:

    RUN['log']('in match %r' % RUN['space'].spaceno)

Runs forever, once per match:

    n = RUN['state']
    n['beats'] = 0
    def tick(run):
        n['beats'] += 1


Reloading
---------

A file re-executes when its mtime changes, at the next trigger for its bucket,
or immediately via `bs_autorun.trigger('on_match')` in the Python tab. The
module namespace is kept between loads, so old top-level state survives unless
the source overwrites it. If the new source drops a `tick` or `stop` hook the
old one is discarded.

Editing cmd.py restarts the whole chain: the bridge reruns it on the next
mtime poll, which reloads bs_runtime, bs_movement and bs_autorun.


Off switch
----------

Create pyexec/autorun/DISABLED to stop all triggers. Ticks already registered
are stopped on the next pump. Delete the file to resume; no restart needed.

`bs_autorun.stop()` unregisters everything and restores StoryTick.doRemove.
`bs_autorun.start()` puts it back.


Status
------

ipc/autorun_status.txt is rewritten every few seconds:

  bs_autorun  started=1 registered=1 disabled=0
  live=15/match/1a2b3c/4d5e6f
  login=7f000001/1234567
  pending=0 tickers=1 runs=4
  last=on_match 14:02:11
  on_login=1 on_hall=0 on_match=1 on_tick=1
  err=

ipc/autorun.log carries the run/exec/tick trail; ipc/autorun_heartbeat.txt is
written by the example tick script and is the quickest proof the scheduler
survived a match reset.


Rules that matter
-----------------

* Payloads only run when the space reports loaded. Running game Python while
  the first handshake is in flight stalls the loading bar at 98/99%; the gate
  in _gate() is the reason on_login fires "already in", not at the login
  screen.
* A tick that raises is dropped after 12 consecutive errors (MAX_TICK_ERRORS).
  The error lands in ipc/autorun.log with its traceback.
* Tick functions must not be named AIMUpdate or EspUpdate: doAdd scans for
  those names and uploads StoryTickTrace when it finds one.
* The two resident entries are protected from Remove() and from
  ClearAllStoryTick(). Only a full reload of the story_tick module can drop
  them; cmd.py rerunning, or bs_autorun.trigger(), restores them.
