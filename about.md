# Coop Level Editor

Build one level together with a friend, live. You place a block, they see it
appear. They pick a colour, your background changes.

## Getting in

**To host** - open your level in the editor and tap the round **co-op button**
at the top right, next to pause. Press **Create Room**. Your level becomes the
room's level.

**To join** - go to **My Levels**, tap the same round button on the left, and
press **Join** next to the room. You build in a temporary copy that is deleted
when you leave. Your own levels are never touched.

Both of you need the same version of the mod.

## In a room

The button shows a small dot: green when your partner is with you, yellow while
you wait or load, grey when you are not in a room, red when offline. A red
number means unread chat.

- **Chat** - type to each other. Korean and other scripts work too: the chat
  window draws with your device's own font.
- **Go to Partner** - jump your view to where your partner is looking.
- **Resync** - pull the room's level again if the two of you have drifted
  apart.
- **Leave** - leave the room.

You see your partner's cursor, and an orange outline around whatever they have
selected.

## What travels

Objects and everything about them: position, rotation, scale, colour, groups,
trigger settings. Deleting travels too, and so does undo. Background, ground,
colours and the song are shared as well. Whoever changes them last wins.

## Rooms

A room stays open while someone is in it. Set a password when you create one to
keep others out; locked rooms show a `*` in the list.

## If something looks wrong

Press **Resync** first. The **i** button in the co-op window shows the mod and
server versions and a line of numbers: `obj 110/110` is how many objects your
level holds and how many are paired with the room. Those should match, and so
should your partner's.

## Server

Rooms run through a small relay server. The default one is free and shared, so
it sleeps when nobody uses it and takes a few seconds to wake. You can point the
mod at your own in the settings; the server is in the source repository.
