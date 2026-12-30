# Moving to another module

A new board, or a replacement for a broken one, can take over from an old module without anyone being invited again. The
app saves everything the old module keeps to a file, and the new module becomes the old one: same ID, same keys. Phones,
the relay, alerts, the calendar link and Home Assistant all carry on.

1. **Save a backup** of the old module: Settings → Backup and move. Choose a password for the file. Both modules need
   firmware with this screen, so update the old one first.
2. **Unplug the old module** and plug in the new one.
3. **Set the new one up** as usual: put it on your Wi-Fi, add it in the app, and claim it with the controller's dial.
4. **Restore** on the new module: Settings → Backup and move → Choose a backup. It restarts as the old module.

Keep the old module unplugged after that. Two modules with one identity compete for the relay, and phones flip between
them. To use the old board for something else, hold its BOOT button for 10 seconds first: it forgets everything and goes
back to its own ID.

It's worth saving a backup before you need one: a module that has died can't make it.

## What's in it

Everyone's access and invites, the module's keys, remote access, alert sign-ups, zone and program names, smart watering
and what it has learned, feeding, mowing, valve boxes and their photos, weather and rules, the web page password, Home
Assistant's settings, watering history and the activity log.

Not in it: the Wi-Fi network (the new module is already on yours) and the programs themselves, which live in the
controller.

## Keeping it safe

- The file holds the module's private keys, so it's encrypted with your password (PBKDF2-SHA256, 600,000 rounds, then
  ChaCha20-Poly1305). Nobody can open it without the password, including you.
- Between the module and the phone it's sealed to a one-time key, so it can't be read off the Wi-Fi.
- Only an owner's phone can save or restore one, never the web page or an API key. A new module has to be claimed at the
  controller first, so nobody on the network can take one over with a backup of their own.
- The phone that restores always ends up an owner, even if the old module didn't know it: a lost phone doesn't lock you
  out, as long as you have the file and its password.
