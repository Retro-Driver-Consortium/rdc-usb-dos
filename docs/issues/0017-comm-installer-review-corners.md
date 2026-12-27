# 0017 - Communications installer: corners left open at review

**State:** open; recorded as known limits of the communications driver's installer and uninstaller (design record 0016, step 7g; `docs/testing/comm-installer.md`). Found by delta reviews of the installer and its settings check; read on the host only, no DOS guest.

## What was seen

Reviewers found these by injecting faults or by building adversarial source in the host fixtures. None is met by an ordinary install or uninstall.

- A `/K` retry of an uninstall that failed earlier, whose write of `RDCUTX.KEP` itself fails, stops with nothing changed and says to run again with `/K`; a run without `/K` after that, by a user who ignores the text, still takes the earlier deletion request. Likewise an interruption after the keep record is written and before the retry ends can leave a keep record that setup retires as completed. Both need a second failure or a power cut inside one retry.
- A crash at one precise instant between the retirement of `RDCUTX.PKG` or `RDCUTX.FIN` and the deletion of `RDCUUNI.EXE` leaves a record that setup and the uninstaller retire on their next run when the uninstaller is absent; the reviews found the ordered cases closed and no case left that blocks setup.
- The settings check (`scripts/check-settings.py`) resolves the profile names the installer writes, and rejects a binding that an earlier macro or an unresolved quoted include could shadow. It does not see a declaration that a header included inside a function body introduces, nor a repository header whose name differs from a compiler header only by case. Both need deliberate shadowing in this repository's own installer source.

## State

Open for the items above. Fixed: an ordinary `/K` retry of an uninstall that failed earlier wrote `RDCUTX.KEP` after its cleanup, so a failed write followed by a run without `/K` deleted the package files. The retry now writes the keep record before it changes anything, stops with nothing changed if the write fails, and retires the record again when its transaction is undone; a host test with an injected write failure and an altered copy hold it. The settings-check items are held by the review of any change to `src/installer`. Close them when a guest reading or a change of the check shows them gone.
