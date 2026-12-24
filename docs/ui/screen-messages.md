# The message history

Code: `src/ui/screens/MessageListScreen.{h,cpp}`; tests in `test/test_screen_messages/`. What came in and what went out, one list each, and one message at a time to read.

| View | Shows | Keys |
|---|---|---|
| list | two lines a row: who and when with the marks, under it the start of the text | arrows, Read (Enter), `O` the other list, `X` delete (the hint "X: delete message" under the rows, when there is a message) |
| message | the head, the whole text wrapped and scrolled by the arrows, the hint "X: delete message" | Back, Reply or Call back, `X` delete |
| delete | "Not read yet. Delete?" and the row of the message, only for one that has not been read | Keep (Back), Delete (Enter) |

**Marks.** `✉` unread, `!` an entry of the device. **An SMS and a radio message say in words what they are** (D-93), in the list, in the message and in the question before deleting: "SMS · Parent One", "Radio · Node One". The word SMS is there only where the profile allows the radio or while the emergency mode is on; elsewhere everything is an SMS. A radio contact is called what the radio calls it and is never looked up in the contact book: a node that gives itself a parent's number as its name must not appear as the parent. For an outgoing message: "(waiting)" while it sits in the queue; over the radio "arrived" or "unconfirmed" when the network said so. An SMS gets no answer from the network, and nothing is written.

**Entries of the device are worded from codes** (`wording::systemEntry`): a missed call from yesterday reads in today's language, a contact renamed since is renamed in it (also while the entry is open: the view asks for its words again at every frame), a failed location reply to a parent is there too.

**Time** is that of the clock's zone (`AppCore::wallClockOf`): `14:32` for today, the date in front for an earlier day (`09/14 14:32`, `14.09. 14:32`), `--:--` for a message that arrived before the time was known.

**Names** too long for the line are shortened with "..." inside the line; a number never is.

**Reply** is offered for a message that came in from a contact — or from anybody where the profile allows free recipients (`freeText`), or from any number while the emergency mode is on (D-96), never for a sender that is a name and no number (`phone::isNumber`) — and goes over the radio if it came by radio; a radio message can be answered whoever sent it while the radio runs (D-90); it leaves the peer in the session and opens the compose page. **Call back** is offered for an entry of the device about a number the child may call (a missed call) and dials through the core. Nothing is offered for an outgoing message, or for a stranger where free recipients are off.

**Delete** is one press of `X`, on the selected message in the list or in the open one, without a question when it has been read (D-97). The list is on show afterwards with the next older message selected (after the oldest, the one above it), so many go by pressing `X` again and again. In the list a message that has not been read (the one marked `✉`, a missed call too) is asked about first; Keep returns to the list and leaves it unread, and another `X` does not answer the question, so pressing `X` through the list stops there. An open message has been read, and since opening one marks the whole history read, nothing is asked after that until something new arrives. No entry is kept from being deleted. On the card a deleted message stays in `messages.log`, marked as deleted ([message-store.md](../core/message-store.md)). The history is a record, not the queue: deleting a message that still waits to be sent does not cancel its sending (the core's rule, pinned here too).

**The selection is a message, not a row.** One that arrives while the list or a message is on show moves the rows and leaves the selection where it was, so `X`, Read and Reply never hit a message the child has not seen. When the selected message is gone meanwhile (the full history dropped its oldest), the key does nothing and the list shows what is selected now.

Opening a message marks the history read (the store has one mark, "everything up to here"). The page opens on the inbox each time. The letters `O` and `X` are keyboard shortcuts, written in the hints.

Received text outside the character set (an emoji, another alphabet) is drawn as the font's box, one for each, as [i18n.md](../core/i18n.md) says; the characters around it are as they were. A message in each language is tested with its accents, the ligatures and the euro sign.

The text of a message is kept to 160 bytes by the history.

## Tests

`test_screen_messages`: the empty lists; order and unread marks; reading marks read; the window in a long list; waiting and delivery marks (queue, radio arrived and unconfirmed, an SMS without a mark); SMS and radio told apart in the list and in the message; a radio contact named like a parent's number; radio in; missed call worded in three languages, also in an open entry; a failed location reply; dates and unknown time; the message view and its hint; scrolling to the end; long names and a number; reply (contact, stranger with and without free text, radio); call back (allowed, not allowed); outgoing; delete (one press in the list and in the message, the next one selected, the question for an unread one and for a missed call, X pressed on stops there, the question stays with its message, a message that arrives is never hit, one the history dropped, the rows stay filled, a waiting message still goes); touch; the character set of what arrives; layout in four languages (the pseudo-language is exempt from the width of the action word beside the arrows only); pictures in English and German.
