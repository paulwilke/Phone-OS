# Behaviour of the application core

This is the inventory of what the application does, taken from the previous code base: the one class that did everything (`EmergencyApp`), its test suite, the application behaviour exercised by the screen tests, and the Wi-Fi controller with its tests. Every row is one observable behaviour, the component that owns it, and the test that pins it. **Every previous test case appears** in the column *Previous* (`EA:` is the application test, `SC:` the screen tests, `WF:` the Wi-Fi tests), or in the list of what is not ported at the end, with the reason.

**One rule stands above the tables:** only the contact book may write to the device and call it (`Profile::mayReceiveFrom`, [contacts.md](core/contacts.md)); the rows PRO-09, PRO-10, MSG-46 to 57 and CAL-39 to 49 pin it, and every other row about incoming texts and calls is about an allowed number. **One exception:** while the emergency mode is on everybody may call and write and be called and written to (D-96, PRO-11, CAL-58 to 60, EMO-01 to 03, EMO-30 to 32).

The application core is split into small components with one owner each, composed by a thin facade (`AppCore`). The core contains **no sentence**: it produces notices and system entries as codes with arguments (`src/app/Notice.h`, `src/app/SystemEntry.h`), and the interface words them from the catalogs when it draws. The only text the core produces is the body of an SMS that leaves the device, and that wording also comes from the catalogs.

| Component | Owns |
|---|---|
| Profile | the settings the behaviour depends on, as a plain struct; no parsing |
| Notices | the notice line: one code with arguments and an expiry |
| Positioning | who wants the receiver on, as independent reasons; the last known fix |
| Messaging | incoming SMS and radio messages, routing, the queue, delivery reports, send failures, deletion |
| Calls | dialling and answering rules, school-time rejection, failed-call reasons, volume |
| Emergency | the SOS flow, the SOS ping and the reply to a remote query, one search at a time |
| Connectivity | cellular on and off, radio start, stop and restart requests, save mode, Wi-Fi |
| EmergencyMode | the emergency mode (D-96): what is chosen in it, kept over a restart; looks on when an SOS begins and changes nothing of it |
| EmergencyRadio | the radio's emergency (D-62): begins with an SOS without a mobile network, lasts until the SOS is ended on the device |
| WifiController | Wi-Fi modes, the idle switch-off, the access point password |
| PowerCoordination | the power policy applied to modem, radio chip and processor; the front light |
| AppCore | the facade: owns the components, `poll()`, the entry points the interface calls, the read-only state |

## How to read the tables

*Test* is the name of the test function in the test directory of the component. *Status* is `open` until the test exists and passes, then `done`. `scripts/check_behaviour.py` checks that every row marked `done` has its test function in the test file, so a row cannot be ticked without a test; with `--complete` it also refuses an `open` row. Rows whose *Previous* column is a dash are behaviours the previous code had but never tested, or that the rewrite makes explicit.


## Profile

Tests in `test/test_profile/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| PRO-01 | The profile holds every setting the behaviour depends on, with defaults that match the previous defaults: message vibration on, call vibration on, call vibration in school time off, modem sleep allowed, remote-query notice 'history', no radio, no free text | `test_defaults_match_the_defaults` | — | done |
| PRO-02 | A quiet-hour window that cannot be read is refused with a reason (the profile reports it, nothing is logged by the core) | `test_an_unreadable_quiet_hour_window_is_refused_with_a_reason` | EA:test_unreadable_quiet_hours_are_reported | done |
| PRO-03 | Quiet hours are evaluated on the clock's epoch and time zone; without a known time there is no lock | `test_school_time_needs_a_known_time` | EA:test_no_lockout_without_known_time | done |
| PRO-04 | The first call contact of the home actions is the SOS recipient when no target is given; with none, there is no recipient | `test_the_sos_recipient_is_the_target_or_the_first_call_contact` | SC:test_without_a_contact_there_is_no_sos_tile | done |
| PRO-05 | The core's log applies the profile's log level at every line, also after the level changed, and never drops a line of the always class | `test_the_log_applies_the_log_level_of_the_profile_but_never_drops_what_must_stay` | — | done |
| PRO-06 | A level that changes while the core runs is followed | `test_the_log_follows_a_level_that_changes_while_the_core_runs` | — | done |
| PRO-07 | A call target is compared with the country code of the contact book | `test_a_call_target_is_compared_with_the_country_code_of_the_book` | — | done |
| PRO-08 | A number may be called when it is in the contact book (any spelling) or a call target of the home actions | `test_who_may_be_called` | EA:test_calls_only_to_known_numbers | done |
| PRO-09 | A number may reach the child (SMS or call) exactly when it is in the contact book in any spelling or is a call target; a name, a short code and nothing are refused | `test_who_may_reach_the_child` | — | done |
| PRO-10 | Receiving and calling are one notion: for every number `mayReceiveFrom` and `mayCall` agree | `test_receiving_and_calling_are_one_notion` | — | done |
| PRO-11 | While the emergency mode is on every phone number may be called and written to, anybody may call and write, and the radio is available; what the parents set does not change and holds again afterwards (D-96) | `test_in_the_emergency_mode_every_number_may_call_and_be_called` | — | done |

## Notices

Tests in `test/test_notices/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| NOT-01 | There is at most one notice; a newer one replaces the older | `test_a_newer_notice_replaces_the_older` | — | done |
| NOT-02 | A notice expires after kNoticeSeconds (8) of uptime and reads as none afterwards | `test_a_notice_expires` | EA:test_alert_expires | done |
| NOT-03 | A notice can be cleared at once | `test_a_notice_can_be_cleared` | — | done |
| NOT-04 | A notice carries its kind and values, and a newer one forgets the values of the older | `test_a_notice_carries_its_values_and_the_next_one_forgets_them` | — | done |
| NOT-05 | Every notice kind can be set and read back unchanged | `test_every_kind_can_be_shown` | — | done |

## Positioning

Tests in `test/test_positioning/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| POS-01 | The receiver is off without a request | `test_the_receiver_is_off_without_a_request` | EA:test_gnss_is_off_without_a_request | done |
| POS-02 | The receiver has independent reasons (start-up fix, SOS choice, SOS ping, remote query, position page, test page); it is on while any holds and one cannot switch off another's | `test_reasons_are_independent` | SC:test_a_running_command_keeps_the_receiver, EA:test_gps_page_keeps_the_receiver_after_the_startup_fix_ends | done |
| POS-03 | A reason that is released switches the receiver off when it was the last | `test_the_last_released_reason_switches_the_receiver_off` | SC:test_gnss_screen_powers_the_receiver_while_open, SC:test_locking_switches_the_receiver_off | done |
| POS-04 | Power is switched through the Power capability, once per change | `test_power_is_switched_once_per_change` | EA:test_locating_switches_gnss_power | done |
| POS-05 | Each reason alone holds the receiver and no other reason is set by it | `test_every_reason_alone_holds_the_receiver` | — | done |
| POS-06 | Holding a reason twice is holding it once; releasing one that is not held changes nothing | `test_holding_a_reason_twice_is_holding_it_once` | — | done |
| POS-07 | A power switch that fails is logged and tried again at the next poll, in both directions | `test_a_switch_that_fails_is_logged_and_tried_again_at_the_next_poll` | — | done |
| POS-08 | The position page keeps the receiver after the start-up fix ends | `test_the_position_page_keeps_the_receiver_after_the_startup_fix_ends` | EA:test_gps_page_keeps_the_receiver_after_the_startup_fix_ends | done |
| POS-09 | An HDOP of 5.0 is usable, 5.1 is not | `test_the_hdop_limit_is_inclusive` | — | done |
| POS-10 | The receiver answers the SOS ping only while it runs | `test_the_receiver_answers_for_the_sos_ping_only_while_it_runs` | — | done |
| POS-11 | The start-up fix ends on the first usable fix (HDOP up to 5) and keeps it | `test_the_startup_fix_ends_on_a_usable_fix` | EA:test_startup_fix_runs_once_then_switches_off | done |
| POS-12 | An inaccurate fix is taken after a minute | `test_an_inaccurate_fix_is_taken_after_a_minute` | EA:test_startup_fix_waits_for_accuracy_but_not_forever | done |
| POS-13 | The start-up fix gives up after three minutes and there is no last fix | `test_the_startup_fix_gives_up_after_three_minutes` | EA:test_startup_fix_gives_up_after_three_minutes | done |
| POS-14 | The last valid fix is kept with its age, whoever asked for the receiver | `test_the_last_fix_keeps_its_age_whoever_asked_for_the_receiver` | EA:test_startup_fix_runs_once_then_switches_off | done |
| POS-15 | A fix from before the last switch-on is never used | `test_a_fix_from_before_the_last_switch_on_is_not_used` | — | done |
| POS-16 | A start-up fix runs out its time even if the receiver cannot be switched on | `test_a_start_up_fix_runs_out_its_time_even_if_the_receiver_cannot_be_switched_on` | — | done |
| POS-17 | Other reasons never end or log a start-up fix that was not requested | `test_the_end_of_a_startup_fix_is_not_claimed_by_other_reasons` | — | done |
| POS-18 | The start-up fix is logged when it starts and when it ends | `test_the_startup_fix_is_logged` | — | done |
| POS-19 | A switch-on that keeps failing is logged at its first failure and once more, with the number of tries, when it works | `test_a_switch_that_keeps_failing_is_logged_once_and_once_more_when_it_works` | — | done |
| POS-20 | A switch-off that keeps failing is logged once, and once more when it works | `test_a_switch_off_that_keeps_failing_is_logged_once` | — | done |
| POS-21 | A start-up fix whose receiver cannot be switched on writes four lines in its three minutes at the loop's pace of 50 passes a second | `test_a_failing_start_up_fix_writes_four_lines_in_three_minutes` | — | done |
| POS-22 | A run of failures that ended because no reason holds the receiver is closed with its count, and the next failure is logged again | `test_a_new_run_of_failures_is_logged_again` | — | done |
| POS-23 | A run of failures that changes direction is closed before the next is logged | `test_a_run_that_changes_direction_is_closed_before_the_next_begins` | — | done |

## SchoolTime

Tests in `test/test_school_time/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-01 | School time is the profile's windows on the clock; the end minute itself is free | `test_school_time_follows_the_profile_and_the_clock` | — | done |
| SCH-02 | Without a known time there is no school time and nothing to lift | `test_no_school_time_without_a_known_time` | EA:test_no_lockout_without_known_time | done |
| SCH-03 | An emergency lifts the lock until exactly the end of the running window | `test_lifting_ends_exactly_at_the_end_of_the_window` | SC:test_sos_in_school_time_needs_five_taps_and_lifts_the_lock | done |
| SCH-04 | The end is counted from the second, not the minute | `test_the_end_is_counted_from_the_second_not_the_minute` | — | done |
| SCH-05 | A lift does not reach a window that begins where it ends | `test_a_lift_does_not_reach_a_window_that_begins_where_it_ends` | — | done |
| SCH-06 | A lift does not reach the next window | `test_a_lift_does_not_reach_the_next_window` | — | done |
| SCH-07 | A window across midnight is lifted until its end | `test_a_window_across_midnight_is_lifted_until_its_end` | — | done |
| SCH-08 | Lifting when no school time runs changes nothing | `test_lifting_when_no_school_time_runs_changes_nothing` | — | done |
| SCH-09 | The lift is logged on every log level | `test_lifting_is_logged_and_never_dropped_from_the_log` | SC:test_sos_in_school_time_needs_five_taps_and_lifts_the_lock | done |
| SCH-33 | A lift ends when that school time would have ended, also when the clock is corrected backwards (D-94) | `test_a_lift_is_not_stretched_when_the_clock_is_corrected_backwards` | — | done |
| SCH-34 | A lift holds when the clock is corrected forwards (D-94) | `test_a_lift_is_not_taken_away_when_the_clock_is_corrected_forwards` | — | done |
| SCH-10 | The windows may change while the device runs | `test_the_profile_may_change_while_the_device_runs` | — | done |
| SCH-35 | The emergency mode has no school time, and the window holds again when it ends (D-96) | `test_the_emergency_mode_has_no_school_time` | — | done |

### Windows that can be switched off

Each window has `enabled` (default true) and a card without windows has one built-in disabled window ([quiet-hours.md](quiet-hours.md)). The page's checkbox and default window are tested by `test/test_web_page/test.mjs`, the generator by `test/test_schema_gen/test_gen.py`, and the scenario `school-time-off` pins that a switched-off window locks nothing in the simulator.

Tests in `test/test_quiet_hours/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-11 | A window that is not enabled never makes school time, leaves the end minute alone and stays in the list | `test_a_disabled_window_never_makes_school_time` | — | done |
| SCH-12 | `add` makes an enabled window unless told otherwise | `test_an_enabled_window_is_the_default_of_add_and_makes_school_time` | — | done |
| SCH-13 | A disabled window does not change the lock or the end minute that the enabled windows report | `test_a_disabled_window_does_not_change_what_the_enabled_ones_report` | — | done |
| SCH-14 | A disabled window across midnight is skipped in the evening and in the morning | `test_a_disabled_window_across_midnight_is_skipped_evening_and_morning` | — | done |
| SCH-15 | A disabled window still counts towards the two windows a day, so that switching it on cannot break the limit | `test_a_disabled_window_still_counts_towards_the_two_a_day` | — | done |

Tests in `test/test_school_time/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-16 | A switched-off window is no school time, and there is nothing for an emergency to lift | `test_a_switched_off_window_is_no_school_time_and_nothing_to_lift` | — | done |

Tests in `test/test_config_loader/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-17 | A card without `[[quiet_hours]]` gets one built-in window, Monday to Friday 08:00 to 12:30, disabled, and no diagnostic | `test_a_card_without_quiet_hours_gets_one_default_window_switched_off` | — | done |
| SCH-18 | `quiet_hours = []`, as the parents' page writes an empty list, is the same as no key | `test_the_empty_array_the_page_writes_is_the_same_as_no_key` | — | done |
| SCH-19 | A missing or unreadable `settings.toml` gets the default window too | `test_a_missing_or_broken_settings_file_gets_the_default_window_too` | — | done |
| SCH-20 | The default window never makes school time, not even Monday morning | `test_a_default_window_never_makes_school_time` | — | done |
| SCH-21 | A card that lists windows gets exactly those, no default added | `test_a_card_that_lists_windows_gets_exactly_those` | — | done |
| SCH-22 | A window without `enabled` is enabled, so a card of before the key locks as before | `test_a_window_without_enabled_is_enabled` | — | done |
| SCH-23 | `enabled = false` is loaded and disabled; `enabled = true` is enabled | `test_a_window_with_enabled_false_is_loaded_and_disabled` | — | done |
| SCH-24 | `enabled` of the wrong type is reported as `wrong-type` and the window stays enabled | `test_enabled_of_the_wrong_type_is_reported_and_the_window_stays_on` | — | done |
| SCH-25 | A card whose only listed window is refused gets no default window | `test_a_card_whose_only_window_is_refused_gets_no_default` | — | done |
| SCH-26 | `enabled` survives the writer, and the default window is written to the card still disabled | `test_enabled_survives_the_writer_and_the_default_is_written_to_the_card` | — | done |

Tests in `test/test_calls/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-27 | A switched-off window does not stop dialling and does not reject an incoming call | `test_a_switched_off_window_does_not_stop_dialling_or_ringing` | — | done |

Tests in `test/test_messaging/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-28 | A switched-off window lets every text vibrate | `test_a_switched_off_window_lets_everybody_vibrate` | — | done |

Tests in `test/test_emergency/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-29 | A switched-off window does not ask for the five SOS taps | `test_a_switched_off_window_does_not_ask_for_five_taps` | — | done |

Tests in `test/test_app_core/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-30 | A switched-off window is no school time in the state the status bar and the lock page draw | `test_a_switched_off_window_is_no_school_time_in_the_state` | — | done |

Tests in `test/test_simulator/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-31 | On the demo card with switched-off windows and on a card without windows, no hour of the week is school time | `test_switched_off_windows_and_the_default_window_never_make_school_time` | — | done |

Tests in `test/test_web_api/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| SCH-32 | The `enabled` flag of a window is stored as a boolean, read back, and a string in its place is refused | `test_the_enabled_flag_of_a_school_time_window_is_stored_and_read_back` | — | done |

## Messaging

Tests in `test/test_messaging/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| MSG-01 | An incoming SMS is stored unread with the sender, and counts as unread | `test_an_incoming_sms_is_stored` | EA:test_incoming_sms_is_stored | done |
| MSG-02 | A remote query is recognised before storing: it is never stored as a message | `test_a_remote_query_is_not_stored_as_a_message` | EA:test_command_sms_is_not_stored_but_logged_and_noticed | done |
| MSG-03 | A remote query from a parent is logged, written as a history entry (kind location-queried) and, when the profile says notify, shown as a notice | `test_a_remote_query_is_logged_recorded_and_noticed_as_the_profile_says` | EA:test_command_sms_is_not_stored_but_logged_and_noticed, SC:test_status_screen_cycles_command_notice | done |
| MSG-04 | A remote query from a number that is not a parent is refused, logged and recorded (kind query-refused); no reply, no receiver | `test_a_refused_remote_query_is_recorded` | EA:test_unauthorized_command_is_logged_and_rejected | done |
| MSG-05 | A remote query never vibrates | `test_a_remote_query_does_not_vibrate` | EA:test_remote_command_does_not_vibrate | done |
| MSG-06 | An incoming SMS vibrates with the message pattern | `test_an_incoming_sms_vibrates_the_message_pattern` | EA:test_incoming_message_vibrates_twice_short | done |
| MSG-07 | Message vibration can be switched off | `test_message_vibration_can_be_switched_off` | EA:test_message_vibration_can_be_switched_off | done |
| MSG-08 | In school time only a parent's message vibrates; the message is stored either way | `test_in_school_time_only_parents_vibrate` | EA:test_message_vibration_in_school_time_only_for_parents | done |
| MSG-09 | An incoming SMS counts as the modem being awake | `test_an_incoming_sms_means_the_modem_is_awake` | EA:test_incoming_sms_counts_as_awake | done |
| MSG-10 | A message is sent by cellular when registered | `test_a_message_goes_by_cellular` | EA:test_send_text_over_network | done |
| MSG-11 | With a network and the radio a text goes by SMS | `test_with_a_network_and_the_radio_a_text_goes_by_sms` | EA:test_cellular_has_priority_over_mesh | done |
| MSG-12 | Without a network a text to a number waits and never takes the radio, not at once and not from the queue (D-93; the previous code sent it to the radio's own contact) | `test_a_text_never_takes_the_radio_and_waits_for_the_network` | EA:test_mesh_takes_over_when_cellular_is_gone | done |
| MSG-13 | With cellular switched off a text waits, and what is written to a radio contact goes over the radio (D-93) | `test_with_cellular_off_a_text_waits_beside_a_running_radio` | EA:test_cellular_off_uses_mesh_and_blocks_calls | done |
| MSG-14 | Without a path the message is queued, shown as waiting, and a notice says so | `test_without_a_path_a_message_is_queued` | EA:test_send_without_network_is_queued_and_sent_later | done |
| MSG-15 | A queued message goes out when the network returns; the waiting notice is replaced by 'message is out' | `test_a_queued_message_goes_out_when_the_network_returns` | EA:test_send_without_network_is_queued_and_sent_later | done |
| MSG-16 | A queued text stays in the queue when the radio comes up (D-93) | `test_a_queued_text_stays_when_the_radio_comes_up` | EA:test_without_cellular_and_without_mesh_it_waits | done |
| MSG-17 | The queue holds kOutboxSize (8); one more is refused with a notice | `test_the_queue_is_bounded` | EA:test_queue_is_bounded | done |
| MSG-18 | A message waiting without any path does not keep the modem awake | `test_a_message_without_any_path_does_not_keep_the_modem_awake` | EA:test_waiting_message_without_any_path_does_not_block_sleep | done |
| MSG-19 | A waiting text is pending work while the modem is on | `test_a_waiting_text_is_pending_work_while_the_modem_is_on` | EA:test_pending_message_wakes_the_modem | done |
| MSG-20 | Without radio attached everything works as before | `test_without_a_radio_everything_works_as_before` | EA:test_without_mesh_attached_everything_works_as_before | done |
| MSG-21 | A profile without the radio never sends by radio | `test_a_profile_without_the_radio_never_sends_by_radio` | EA:test_persona_without_mesh_never_uses_it | done |
| MSG-22 | A profile without the radio ignores incoming radio messages | `test_a_profile_without_the_radio_ignores_incoming_radio_messages` | EA:test_persona_without_mesh_ignores_incoming_mesh | done |
| MSG-23 | An incoming radio message is stored with the radio contact's name | `test_an_incoming_radio_message_is_stored` | EA:test_incoming_mesh_message_lands_in_the_history | done |
| MSG-24 | An explicit radio send goes to the named radio contact and is not routed through cellular; refused with a notice when the radio is not usable | `test_an_explicit_radio_send` | — | done |
| MSG-25 | A radio message is marked confirmed when the radio says it arrived, and logged | `test_a_radio_message_is_marked_confirmed` | EA:test_mesh_message_is_marked_confirmed | done |
| MSG-26 | A radio message without confirmation is marked so and a notice says so | `test_a_radio_message_without_confirmation_says_so` | EA:test_mesh_message_without_confirmation_says_so | done |
| MSG-27 | Delivery reports are matched to messages in the order of sending | `test_two_radio_messages_keep_their_order` | EA:test_two_mesh_messages_keep_their_order | done |
| MSG-28 | Only a few reports are awaited: the oldest is forgotten and stays unconfirmed | `test_the_oldest_awaited_report_is_forgotten` | — | done |
| MSG-29 | An SMS has no delivery state | `test_an_sms_has_no_delivery_state` | EA:test_sms_has_no_delivery_state | done |
| MSG-30 | A message the modem refuses after accepting it is logged with the modem's reason, written as a history entry (kind sms-rejected), noticed, vibrates the failure pattern and is reported to a running SOS ping | `test_a_modem_send_failure_is_recorded_noticed_and_reported` | — | done |
| MSG-31 | A message is deleted from the history by its number | `test_a_message_can_be_deleted` | — | done |
| MSG-32 | Empty recipient or empty text is refused | `test_empty_recipient_or_text_is_refused` | — | done |
| MSG-33 | Sending writes a log line with the path | `test_sending_is_logged` | — | done |
| MSG-34 | After school time everybody's message vibrates again | `test_after_school_time_everybody_vibrates_again` | — | done |
| MSG-35 | A remote query that finds a search running is logged as busy and still recorded | `test_a_remote_query_while_a_search_runs_is_logged_as_busy` | — | done |
| MSG-36 | The queue goes out in the order it was filled | `test_the_queue_goes_out_in_order_and_keeps_what_cannot_leave_yet` | — | done |
| MSG-37 | A delivery report nobody waits for is ignored | `test_a_report_nobody_waits_for_is_ignored` | — | done |
| MSG-38 | Deleting a waiting message does not cancel its sending | `test_deleting_a_waiting_message_does_not_cancel_it` | — | done |
| MSG-39 | A waiting message pushed out of the history by newer ones is still sent | `test_a_message_that_left_the_history_while_waiting_is_still_sent` | — | done |
| MSG-40 | A message the modem refuses stays in the queue while the others go, and goes at the next poll | `test_a_message_the_modem_refuses_stays_in_the_queue_while_the_others_go` | — | done |
| MSG-41 | A text longer than the modem takes is refused instead of waiting for ever | `test_a_text_longer_than_the_modem_takes_is_refused_instead_of_waiting_for_ever` | — | done |
| MSG-42 | An empty radio text is refused without a notice | `test_an_empty_radio_text_is_refused_quietly` | — | done |
| MSG-43 | A queued message keeps its full text although the history keeps 160 bytes | `test_a_long_queued_message_keeps_its_full_text` | — | done |
| MSG-44 | The history text is cut on a character boundary | `test_the_history_text_is_cut_on_a_character_boundary` | — | done |
| MSG-45 | The failure of a reply the Emergency hook calls silent stays out of the child's sight: logged only | `test_the_failure_of_a_silent_reply_stays_out_of_the_childs_sight` | — | done |
| MSG-46 | An SMS from a number that is not in the contact book is dropped without a trace: not stored, not unread, no vibration, no notice, no reply | `test_an_sms_from_a_stranger_is_dropped_without_a_trace` | — | done |
| MSG-47 | The drop is logged with the number and the start of the text (the owner's decision of 2026-10-06), on an always-kept line | `test_the_drop_is_logged_with_the_number_and_the_start_of_the_text` | — | done |
| MSG-48 | A stranger in another spelling is logged in the canonical form | `test_a_stranger_in_another_spelling_is_logged_in_the_canonical_form` | — | done |
| MSG-49 | A sender that is a name or empty is dropped and logged as a non-numeric sender with its name and text; a short code is a number | `test_a_sender_that_is_no_number_is_dropped_and_logged_by_its_name` | — | done |
| MSG-50 | An empty text from a stranger is dropped | `test_an_empty_text_from_a_stranger_is_dropped` | — | done |
| MSG-51 | An empty text from a contact is stored as before | `test_an_empty_text_from_a_contact_is_stored_as_before` | — | done |
| MSG-52 | Every spelling of a contact's number is let through | `test_every_spelling_of_a_contact_is_let_through` | — | done |
| MSG-53 | The target of a call action may write too | `test_the_target_of_a_call_action_may_write` | — | done |
| MSG-54 | A stranger in school time leaves nothing either | `test_a_stranger_in_school_time_leaves_nothing_either` | — | done |
| MSG-55 | A stranger cannot use the remote query: no answer, no refusal entry, no notice | `test_a_stranger_cannot_use_the_remote_query` | — | done |
| MSG-56 | A flood of 100 texts from a stranger leaves the history, the unread count and the vibration untouched | `test_a_flood_from_a_stranger_leaves_the_history_untouched` | — | done |
| MSG-57 | A dropped SMS still proves the modem awake | `test_a_dropped_sms_still_proves_the_modem_awake` | — | done |
| MSG-58 | A flood of 100 texts from a stranger is one log line and, ten minutes later, one summary | `test_a_flood_of_a_hundred_texts_from_a_stranger_is_one_line_and_one_summary` | — | done |
| MSG-59 | The text of a dropped message is in the log cut clean at 120 characters, without control characters; an empty text has no text part | `test_the_text_of_a_dropped_message_is_in_the_log_cut_clean_and_without_control_characters` | — | done |
| MSG-60 | While the radio runs, a radio message from anybody is stored and counted unread, whatever `[radio] peer` says (D-90) | `test_a_radio_message_from_anybody_is_stored_and_counted_unread` | — | done |
| MSG-61 | A profile without the radio stores no radio message | `test_a_profile_without_the_radio_stores_no_radio_message` | — | done |
| MSG-66 | A queued text is no work with cellular off, also when the radio runs, and keeps nothing awake | `test_a_text_that_cannot_leave_is_no_work` | — | done |
| MSG-67 | Detaching the radio takes the reports it has already, marks every message still awaiting one unconfirmed with the notice and a log line, and the next radio's first report goes to its own message | `test_detaching_the_radio_takes_its_reports_and_marks_the_rest_unconfirmed` | — | done |
| MSG-68 | Attaching the radio that is attached already changes nothing: its messages keep awaiting their reports | `test_attaching_the_same_radio_again_keeps_its_messages_awaiting_their_reports` | — | done |
| MSG-69 | The text of an emergency has places of its own when the child's texts fill the queue, and leaves before them (D-94) | `test_an_emergency_text_has_places_of_its_own_and_leaves_first` | — | done |
| MSG-70 | The places for an emergency are bounded too | `test_the_places_for_an_emergency_are_bounded_too` | — | done |
| MSG-71 | A radio message vibrates the message pattern, once for what came together (D-95) | `test_a_radio_message_vibrates_like_an_sms` | — | done |
| MSG-72 | With message vibration off a radio message is stored and does not vibrate | `test_a_radio_message_does_not_vibrate_with_message_vibration_off` | — | done |
| MSG-73 | In school time a radio message does not vibrate, whatever name it carries, until an emergency lifts the lock | `test_in_school_time_a_radio_message_does_not_vibrate_until_an_emergency_lifts_it` | — | done |
| MSG-74 | A text to what is no phone number is refused and never waits, that of an emergency included | `test_a_text_to_what_is_no_number_is_refused_and_never_waits` | — | done |
| MSG-75 | An unread message that is deleted counts as unread no more, and the others stay unread (D-97; the page asks before it deletes one, `test_screen_messages`) | `test_an_unread_message_deleted_counts_no_more_and_the_others_stay_unread` | — | done |

## Dropped lines

Tests in `test/test_drop_log/`. What the device turns away is logged once per sender per ten minutes ([log-level.md](core/log-level.md)).

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| DRP-01 | A flood of 100 from one number is one line, and one summary when the ten minutes are over, written once | `test_a_flood_of_a_hundred_from_one_number_is_one_line_and_one_summary` | — | done |
| DRP-02 | Without a tick the next drop writes the summary, then its own line | `test_the_summary_is_written_by_the_next_drop_when_nobody_ticks` | — | done |
| DRP-03 | Two senders are counted apart | `test_two_senders_are_counted_apart` | — | done |
| DRP-04 | One number in three spellings is one sender; a name is one sender by its text | `test_one_number_in_three_spellings_is_one_sender_and_a_name_is_one_sender_by_its_text` | — | done |
| DRP-05 | After more than ten minutes a drop writes a line again, with its text | `test_a_gap_of_more_than_ten_minutes_writes_a_line_again` | — | done |
| DRP-06 | A clock that jumps back does not stall the log | `test_a_clock_that_jumps_back_does_not_stall_the_log` | — | done |
| DRP-07 | The table is bounded; a flood of different numbers gets a line each | `test_the_table_is_bounded_and_a_flood_of_numbers_gets_a_line_each` | — | done |
| DRP-08 | The first line has the text and nothing else of the message | `test_the_first_line_has_the_text_and_nothing_else_of_the_message` | — | done |
| DRP-09 | A control character in the text is replaced by a space | `test_control_characters_are_replaced_by_a_space` | — | done |
| DRP-10 | A text of 500 characters is cut at 120, by characters and not by bytes | `test_a_long_text_is_cut_at_a_hundred_and_twenty_characters` | — | done |
| DRP-11 | An empty text has no text part | `test_an_empty_text_has_no_text_part` | — | done |
| DRP-12 | A call has no text and shares the window with the texts of the same number; a withheld number is its own line | `test_a_call_has_no_text_and_shares_the_window_with_the_texts_of_the_same_number` | — | done |
| DRP-13 | No log level drops any of these lines | `test_no_line_is_ever_dropped_by_a_log_level` | — | done |

## Calls

Tests in `test/test_calls/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| CAL-01 | A child may only call allowed numbers; others get a 'not allowed' notice and nothing is dialled | `test_only_allowed_numbers_are_dialled` | EA:test_calls_only_to_known_numbers | done |
| CAL-02 | A number in another spelling, and a listed contact who is not a parent, may be called | `test_a_number_in_another_spelling_and_a_listed_non_parent_may_be_called` | EA:test_calls_only_to_known_numbers | done |
| CAL-03 | The rules apply in a fixed order: school time, the number, cellular power, the network | `test_the_rules_are_applied_in_this_order` | — | done |
| CAL-04 | Dialling is refused in school time with 'school time until HH:MM' | `test_dialling_is_refused_in_school_time` | EA:test_child_cannot_call_during_school_time, SC:test_tapping_call_tile_in_school_time_stays_home_and_says_why | done |
| CAL-05 | Dialling works outside school time | `test_dialling_works_outside_school_time` | EA:test_calling_works_outside_school_time | done |
| CAL-06 | Dialling is refused with cellular switched off | `test_dialling_is_refused_with_cellular_off` | EA:test_cellular_off_uses_mesh_and_blocks_calls | done |
| CAL-07 | Dialling is refused without a network | `test_dialling_is_refused_without_a_network` | EA:test_call_without_network_fails_with_alert | done |
| CAL-08 | A dial the modem refuses leaves no call behind | `test_a_refused_dial_leaves_no_call` | — | done |
| CAL-09 | An incoming call names the caller as the current peer | `test_an_incoming_call_names_the_peer` | EA:test_incoming_call_and_missed_call_note | done |
| CAL-10 | A missed call is a history entry (kind missed-call, peer the caller) and clears the peer, so a callback is possible | `test_a_missed_call_is_recorded` | EA:test_incoming_call_and_missed_call_note, SC:test_missed_call_offers_callback | done |
| CAL-11 | Answering and hanging up go to the modem; hanging up clears the peer | `test_answer_and_hang_up` | SC:test_incoming_call_wakes_and_shows_caller | done |
| CAL-12 | A ringing call vibrates the ring pattern every two seconds until it stops, and not at all while nothing rings | `test_ringing_vibrates_until_it_stops` | EA:test_ringing_vibrates_until_it_stops, EA:test_no_vibration_while_nothing_happens, EA:test_ring_uses_the_ring_pattern | done |
| CAL-13 | Call vibration can be switched off | `test_call_vibration_can_be_switched_off` | EA:test_call_vibration_settings_and_the_priority_of_school_time | done |
| CAL-14 | Every incoming call in school time, parents included, is rejected without ringing; the notice names a known caller | `test_every_call_in_school_time_is_rejected_silently_and_named` | EA:test_every_call_in_school_time_is_rejected_silently_and_named | done |
| CAL-15 | A call rejected in school time is in the history as a missed call, so the parents see who tried | `test_a_rejected_call_is_in_the_history_as_missed` | — | done |
| CAL-16 | After school time a call rings and is not rejected | `test_a_call_after_school_time_rings_and_is_not_rejected` | — | done |
| CAL-17 | An unknown caller in school time is rejected silently: no notice, no entry (see CAL-39) | `test_a_stranger_is_rejected_in_school_time_too_and_without_a_notice` | — | done |
| CAL-18 | Vibration for calls in school time is a setting that defaults to off; switched on it vibrates and still rejects | `test_call_vibration_in_school_time_is_a_setting` | EA:test_call_vibration_settings_and_the_priority_of_school_time | done |
| CAL-19 | A contact's call without a number yet is neither rung nor rejected until the number arrives or three seconds pass | `test_a_call_without_a_number_yet_is_neither_rung_nor_rejected` | EA:test_call_without_number_yet_is_neither_rung_nor_rejected | done |
| CAL-20 | A call that never shows a number is rejected after three seconds, silently, in school time (the same as at any time: CAL-43) | `test_a_call_without_a_number_is_rejected_after_three_seconds` | EA:test_call_without_a_number_is_rejected_after_a_short_wait_in_school_time | done |
| CAL-21 | The modem reports an incoming call twice; it is rejected once | `test_an_incoming_call_is_rejected_once` | — | done |
| CAL-22 | A busy line is reported with the callee's name, vibrates the failure pattern and is recorded (call-failed busy) | `test_a_busy_line_is_reported` | EA:test_failed_call_says_why_busy, EA:test_failed_call_vibrates_the_failure_pattern | done |
| CAL-23 | No answer is reported | `test_no_answer_is_reported` | EA:test_failed_call_says_no_answer | done |
| CAL-24 | A dial failure on an SMS-only network says so | `test_a_dial_failure_on_an_sms_only_network_says_so` | EA:test_dial_failure_on_sms_only_network_names_it | done |
| CAL-25 | A dial failure without a network says so | `test_a_dial_failure_without_a_network_says_so` | EA:test_dial_failure_without_network_says_no_network | done |
| CAL-26 | A dial failure otherwise is still reported | `test_a_dial_failure_is_still_reported` | EA:test_dial_failure_otherwise_is_still_reported | done |
| CAL-27 | A call that never connected and ended is a failure, a connected one is not, one the child hung up is not | `test_an_unconnected_end_is_a_failure` | EA:test_unconnected_end_counts_as_failure_but_normal_end_does_not | done |
| CAL-28 | A failure event without a number names the number that was dialled | `test_a_failure_without_a_number_in_the_event_names_the_number_dialled` | — | done |
| CAL-29 | A ring that begins at uptime zero is timed from zero | `test_a_ring_at_uptime_zero_is_timed_from_zero` | — | done |
| CAL-30 | A ringing call without a number does not vibrate, whatever the school-time vibration setting says: nothing rings before the caller is known | `test_a_ringing_call_without_a_number_does_not_vibrate_even_when_school_time_would_allow_it` | — | done |
| CAL-31 | Two calls in a row in school time are both rejected | `test_two_calls_in_a_row_in_school_time_are_both_rejected` | — | done |
| CAL-32 | After a failed call the state is clean: a second call works and its normal end reports nothing | `test_the_state_after_a_failed_call_is_clean` | — | done |
| CAL-33 | The modem's own reason goes to the log with the failure | `test_the_modems_reason_is_logged` | — | done |
| CAL-34 | Calls are logged: incoming, connected, ended | `test_calls_are_logged` | — | done |
| CAL-35 | Volume changes only during a call and stops at 0 and 7 | `test_volume_only_during_a_call_and_within_range` | EA:test_volume_only_during_a_call, EA:test_volume_stops_at_the_ends, SC:test_call_screen_changes_volume_with_w_and_s, SC:test_no_volume_outside_a_call | done |
| CAL-36 | A modem that cannot set the volume reports so | `test_a_modem_without_volume_support` | — | done |
| CAL-37 | The default volume is set through the modem | `test_the_default_volume_is_set` | SC:test_options_toggle_message_vibration_and_volume | done |
| CAL-38 | A call counts as active while dialling, ringing or connected | `test_a_call_is_active_while_dialling_ringing_or_connected` | SC:test_no_autolock_during_call | done |
| CAL-39 | A call from a number that is not in the contact book is hung up at once: no ring, no vibration, no notice, no history entry, no peer, and the device shows no call | `test_a_stranger_is_hung_up_at_once_without_a_trace` | — | done |
| CAL-40 | The rejection of a stranger is one log line with the number, on an always-kept line; the number withheld likewise | `test_the_rejection_of_a_stranger_is_one_log_line_with_the_number` | — | done |
| CAL-41 | A stranger does not vibrate even when school-time vibration is on | `test_a_stranger_does_not_vibrate_even_when_school_time_vibration_is_on` | — | done |
| CAL-42 | A stranger whose number arrives late is rejected when it arrives; nothing rang meanwhile | `test_a_stranger_who_is_announced_late_is_rejected_when_the_number_arrives` | — | done |
| CAL-43 | A hidden number is rejected after three seconds at any time of day | `test_a_hidden_number_is_rejected_after_three_seconds_at_any_time_of_day` | — | done |
| CAL-44 | A hidden number is rejected once and leaves no missed call | `test_a_hidden_number_is_rejected_once_and_leaves_no_missed_call` | — | done |
| CAL-45 | A contact whose number arrives late, in any spelling, rings from then on | `test_a_contact_whose_number_arrives_late_rings_from_then_on` | — | done |
| CAL-46 | The target of a call action may call the child | `test_the_target_of_a_call_action_may_call` | — | done |
| CAL-47 | A stranger calling again is rejected again | `test_a_stranger_calling_again_is_rejected_again` | — | done |
| CAL-48 | A stranger does not disturb the call of a contact | `test_a_stranger_does_not_disturb_the_calls_of_contacts` | — | done |
| CAL-49 | A call the child dialled is not hidden by the rule | `test_a_call_we_dialled_is_not_hidden_by_the_rule` | — | done |
| CAL-50 | A flood of calls from a stranger is one log line and one summary; every call is hung up all the same | `test_a_flood_of_calls_from_a_stranger_is_one_line_and_one_summary` | — | done |
| CAL-51 | A dial without IMS is refused with the reason "calls not ready" and starts nothing: no call, no history entry | `test_a_dial_without_ims_is_refused_with_the_reason_and_starts_nothing` | — | done |
| CAL-52 | A dial on an SMS-only network is refused with that reason | `test_a_dial_on_an_sms_only_network_is_refused_with_that_reason` | — | done |
| CAL-53 | A dial failure the modem names "not ready" is reported with that reason (notice, history entry) | `test_a_dial_failure_that_the_modem_calls_not_ready_says_so` | — | done |
| CAL-54 | A dial failure without a code while the IMS is missing says "not ready" | `test_a_dial_failure_without_a_code_while_the_ims_is_missing_says_not_ready` | — | done |
| CAL-55 | A modem restart while dialling is a failed call with the reason "modem restarted", with the modem's line in the log | `test_a_modem_restart_while_dialling_is_reported_as_such_and_logged` | — | done |
| CAL-56 | A modem restart in a connected call is an end, not a failure | `test_a_modem_restart_in_a_connected_call_is_an_end_not_a_failure` | — | done |
| CAL-57 | A dial the modem refuses outright says "did not connect" | `test_a_refused_dial_with_a_code_of_refused_says_not_connected` | — | done |
| CAL-58 | In the emergency mode a stranger rings, in school time too, and is recorded as missed | `test_a_stranger_rings_and_is_recorded_as_missed_in_the_emergency_mode` | — | done |
| CAL-59 | In the emergency mode a call without a number rings after three seconds and can be answered | `test_a_hidden_number_rings_after_three_seconds_in_the_emergency_mode` | — | done |
| CAL-60 | After the emergency mode a call without a number is rejected again | `test_after_the_emergency_mode_a_hidden_number_is_rejected_again` | — | done |

## Emergency

Tests in `test/test_emergency/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| EME-01 | The SOS recipient is the target or the first call contact; without one SOS cannot begin | `test_without_a_recipient_sos_cannot_begin` | SC:test_without_a_contact_there_is_no_sos_tile | done |
| EME-02 | SOS works in school time | `test_sos_works_in_school_time` | EA:test_sos_works_during_school_time | done |
| EME-03 | Pressing SOS starts the receiver at once, before any choice | `test_pressing_sos_starts_the_receiver_at_once` | SC:test_sos_tile_starts_the_ping_and_shows_progress | done |
| EME-04 | Choosing emergency or pickup starts the ping to the recipient; the ping holds the receiver | `test_choosing_starts_the_ping` | SC:test_sos_tile_starts_the_ping_and_shows_progress | done |
| EME-05 | The ping sends the position after the minimum time, to the first contact, with the coordinates | `test_the_ping_sends_the_position` | SC:test_sos_ping_sends_the_position_after_waiting | done |
| EME-06 | The receiver is off again after the ping ends | `test_the_receiver_is_off_after_the_ping` | SC:test_sos_ping_sends_the_position_after_waiting | done |
| EME-07 | Leaving the choice sends nothing and releases the receiver | `test_leaving_the_choice_sends_nothing` | SC:test_sos_can_be_cancelled | done |
| EME-08 | Without a choice the emergency goes out after 40 seconds | `test_the_emergency_goes_out_by_itself_after_40_seconds` | SC:test_sos_goes_out_by_itself_after_the_countdown | done |
| EME-09 | Pickup sends the other text | `test_pickup_sends_the_other_text` | SC:test_sos_pickup_sends_the_other_text | done |
| EME-10 | In school time five taps send the emergency and lift the school-time lock to the end of the current window; fewer do nothing | `test_five_taps_in_school_time_lift_the_lock` | SC:test_sos_in_school_time_needs_five_taps_and_lifts_the_lock | done |
| EME-11 | The lift is logged and ends with the school time | `test_the_lift_is_logged_and_ends_with_the_school_time` | SC:test_sos_in_school_time_needs_five_taps_and_lifts_the_lock | done |
| EME-12 | Leaving the school-time warning has no effect, the lock stays | `test_leaving_the_school_time_warning_has_no_effect` | SC:test_sos_warning_in_school_time_can_be_left_without_effect | done |
| EME-13 | The outcome of a ping is told once by haptic: sent three short, failed short-long | `test_the_outcome_is_vibrated_once` | EA:test_sos_done_vibrates_three_short_once | done |
| EME-14 | A remote query is answered like an SOS ping: receiver on, wait for a good fix, one SMS to the asker with coordinates and no alarm word, receiver off, the child notices nothing, the log says sent | `test_a_remote_query_is_answered_like_an_sos_ping` | EA:test_where_are_you_is_answered_like_an_sos_ping_without_a_link_and_silently | done |
| EME-15 | A remote query never vibrates, also at its end | `test_a_remote_query_never_vibrates` | EA:test_where_are_you_is_answered_like_an_sos_ping_without_a_link_and_silently | done |
| EME-16 | One search at a time: a second query while one runs is answered busy | `test_a_second_query_is_busy` | — | done |
| EME-17 | An emergency replaces a running query reply | `test_an_emergency_replaces_a_query_reply` | — | done |
| EME-18 | A remote query while an SOS runs is answered busy | `test_a_query_during_an_sos_is_busy` | — | done |
| EME-19 | The SMS wording is in the SMS language of the profile, whatever the interface language | `test_the_sms_is_worded_in_the_sms_language` | — | done |
| EME-20 | The child's name and the map template of the profile go into the text | `test_the_name_and_the_map_template_go_into_the_text` | — | done |
| EME-21 | The host's leave() releases the receiver when the screen closes | `test_leave_releases_the_receiver` | — | done |
| EME-22 | Without an explicit target and without a contact ticked `sos` the first call target is the recipient | `test_the_first_call_target_is_the_default_recipient` | — | done |
| EME-23 | A second press keeps the countdown, and a press while a ping runs changes nothing | `test_pressing_sos_again_keeps_the_countdown_and_a_running_ping` | — | done |
| EME-24 | A text the network refuses after the modem took it is vibrated as failed once, not twice | `test_a_text_the_network_refuses_is_vibrated_as_failed_once` | — | done |
| EME-25 | A text that cannot even be queued fails the ping, vibrates once and releases the receiver | `test_a_text_that_cannot_even_be_queued_is_vibrated_as_failed` | — | done |
| EME-26 | Without any position a text with the waiting time goes out after the timeout | `test_without_a_position_a_text_goes_out_anyway` | — | done |
| EME-27 | The failure of a query reply is logged and written once to the history as `location-query-failed` naming the parent who asked; the child gets no notice, no vibration and no entry about the refused text | `test_the_failure_of_a_query_reply_is_logged_and_told_in_the_history_but_not_to_the_child` | — | done |
| EME-28 | A query while the SOS choice is open is answered and the choice keeps its receiver | `test_a_query_while_the_choice_is_open_is_answered_and_the_choice_stays` | — | done |
| EME-29 | An unknown SMS language falls back to English | `test_an_unknown_sms_language_falls_back_to_english` | — | done |
| EME-30 | A name changed in the profile is used at the next press | `test_a_changed_name_is_used_at_the_next_press` | — | done |
| EME-31 | Only the reply to a query is silent when the network refuses it: not a message to the same number during the search, not another number | `test_only_the_reply_to_a_query_is_silent_when_the_network_refuses_it` | — | done |
| EME-32 | Leaving after the choice does not stop a running ping | `test_leave_does_not_stop_a_running_ping` | — | done |
| EME-33 | A query reply that cannot even be queued is also told in the history | `test_a_query_reply_that_cannot_even_be_queued_is_told_in_the_history` | — | done |
| EME-34 | A query that the profile keeps out of the history keeps its failure out too (the log has it) | `test_a_query_that_is_kept_out_of_the_history_keeps_its_failure_out_too` | — | done |
| EME-35 | A failed emergency is not written as a failed query | `test_a_failed_emergency_is_not_a_failed_query` | — | done |
| EME-36 | The SOS goes to every contact ticked `sos`, not to the call button, with the same text, told once | `test_the_sos_goes_to_every_ticked_contact_and_not_to_the_call_button` | — | done |
| EME-37 | One refused text of an SOS to several is no failure, and the child is not told | `test_one_refused_text_of_several_is_no_failure_and_the_child_is_not_told` | — | done |
| EME-38 | An SOS to several fails only when every text was refused, vibrated once | `test_the_emergency_fails_only_when_every_text_was_refused` | — | done |
| EME-39 | A query reply goes to its asker alone, whoever is ticked for the SOS | `test_a_query_reply_still_goes_to_its_asker_alone` | — | done |
| EME-40 | An SOS is queued although the child's texts fill the queue (D-94) | `test_an_emergency_is_queued_although_the_childs_texts_fill_the_queue` | — | done |

## Connectivity

Tests in `test/test_connectivity/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| CON-01 | Cellular can be switched off and on; each is logged and noticed; a switch that fails is logged and returns false | `test_cellular_can_be_switched` | EA:test_cellular_off_uses_mesh_and_blocks_calls | done |
| CON-02 | A switched-off or just restarted modem is not asleep | `test_a_switched_modem_is_not_asleep` | — | done |
| CON-03 | Registered means powered on, in a state that is registered and with an operator | `test_registered_needs_power_state_and_operator` | EA:test_cellular_off_uses_mesh_and_blocks_calls | done |
| CON-04 | The network label is data: the operator name shortened, radio, or none | `test_the_network_label_is_data` | EA:test_network_label_names_the_provider_or_the_radio | done |
| CON-05 | The radio starts only on request, and only if the profile allows it | `test_the_radio_starts_only_on_request_and_if_permitted` | EA:test_mesh_starts_only_on_request_and_only_if_permitted | done |
| CON-06 | A restart can be requested | `test_a_restart_can_be_requested` | — | done |
| CON-12 | Wi-Fi is refused on a nearly empty battery unless on the cable; switching it off always works | `test_wifi_is_refused_on_a_nearly_empty_battery` | EA:test_wifi_is_refused_with_a_nearly_empty_battery, EA:test_wifi_on_cable_ignores_the_battery_limit | done |
| CON-13 | Without a Wi-Fi capability nothing happens | `test_without_wifi_nothing_happens` | EA:test_wifi_without_a_web_service_does_nothing | done |
| CON-14 | Wi-Fi requests are logged | `test_wifi_requests_are_logged` | — | done |
| CON-15 | Wi-Fi is off until asked | `test_wifi_is_off_until_someone_asks` | WF:test_wifi_is_off_until_someone_asks | done |
| CON-16 | A switch-on that fails is logged | `test_a_failed_switch_on_is_logged` | — | done |
| CON-18 | An unknown battery level does not refuse Wi-Fi | `test_an_unknown_battery_does_not_refuse_wifi` | — | done |
| CON-19 | poll() keeps the Wi-Fi controller going | `test_poll_keeps_wifi_going` | — | done |
| CON-20 | Save mode switches the modem off at once and Wi-Fi off, refuses switching cellular on or off by hand and Wi-Fi on while it holds, and frees them at its end | `test_save_mode_switches_the_modem_off_wifi_off_and_refuses_the_opposite` | — | done |
| CON-21 | Cellular that was off stays off in save mode and is off again at its end | `test_save_mode_with_cellular_off_before_leaves_it_off` | — | done |
| CON-22 | A radio stop is requested once, and only for a radio that runs | `test_the_radio_stop_is_requested_once_and_only_for_a_radio_that_runs` | — | done |
| CON-23 | A search on demand switches the modem on and off again after 90 seconds without a network | `test_a_search_on_demand_ends_after_the_window_without_a_network` | — | done |
| CON-24 | With the timer at 0 nothing searches by itself, the search on demand still works | `test_timer_zero_never_searches_by_itself` | — | done |
| CON-25 | The timer searches at the set interval, counted from the switching off | `test_the_timer_searches_at_the_set_interval` | — | done |
| CON-26 | A network found during a search keeps the modem on; a network lost starts a new window | `test_a_network_found_keeps_the_modem_on_and_a_lost_one_starts_the_search_again` | — | done |
| CON-27 | Leaving save mode leaves no timer, and a search outside save mode is nothing | `test_leaving_save_mode_stops_the_timer` | — | done |
| CON-28 | A modem switched on again while it is still switching off comes back when it is off; the last wish counts | `test_a_modem_switched_on_while_it_switches_off_comes_back` | — | done |
| CON-29 | Asking for the radio takes back a stop the host has not carried out yet | `test_a_start_takes_back_a_stop_the_host_has_not_carried_out` | — | done |

## The radio's emergency

Tests in `test/test_emergency_radio/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| RAD-01 | An SOS with a mobile network does not begin the emergency | `test_an_sos_with_a_network_does_not_begin_the_radio_emergency` | — | done |
| RAD-02 | An SOS without a network begins it and asks the host for the radio, once | `test_an_sos_without_a_network_begins_it_and_asks_for_the_radio` | — | done |
| RAD-03 | A pickup begins it as well | `test_a_pickup_without_a_network_begins_it_too` | — | done |
| RAD-04 | With the radio not allowed nothing of it happens | `test_with_the_radio_not_allowed_nothing_of_it_happens` | — | done |
| RAD-05 | The reply to a parent's query does not begin it | `test_the_reply_to_a_query_does_not_begin_it` | — | done |
| RAD-06 | Save mode: the modem is off and Wi-Fi is off; switching cellular on or off by hand, or Wi-Fi on, is refused while it lasts | `test_save_mode_switches_the_modem_off_and_wifi_off_and_refuses_the_opposite` | — | done |
| RAD-07 | A stranger's radio message is stored unread outside the emergency and during it (D-90) | `test_a_stranger_is_heard_outside_the_emergency_and_during_it` | — | done |
| RAD-08 | A stranger can be answered during it | `test_a_stranger_can_be_answered_during_the_emergency` | — | done |
| RAD-09 | The SOS text never goes on the radio; without a network it waits in the queue and the emergency goes on | `test_the_sos_text_never_goes_on_the_radio_and_waits_while_there_is_no_network` | — | done |
| RAD-10 | Ending the SOS asks the host to stop the radio and ends save mode | `test_ending_the_sos_stops_the_radio_and_ends_save_mode` | — | done |
| RAD-11 | Cellular that the child had switched off stays off in the emergency, a search switches it on, and it is off again after the emergency | `test_cellular_that_the_child_switched_off_stays_off_until_a_search_and_is_off_after` | — | done |
| RAD-12 | A radio that does not start ends the emergency and gives cellular back | `test_a_radio_that_does_not_start_ends_the_emergency` | — | done |
| RAD-13 | The chip stays awake while the radio runs without a contact (its supply is never cut, D-79) | `test_the_radio_chip_stays_awake_while_the_radio_runs_without_a_contact` | — | done |
| RAD-14 | A search on demand that finds a network keeps the modem on and lets the SOS text out by SMS while the emergency and the radio go on, and the radio sends nothing | `test_a_search_on_demand_that_finds_a_network_lets_the_sos_text_out_by_sms` | — | done |
| RAD-15 | The timer searches and finds the network (the queued SOS text leaves), a network lost again is searched for, then the modem is off; the timer counts from the switching off | `test_the_timer_searches_and_a_lost_network_starts_the_search_again` | — | done |
| RAD-16 | With the timer at 0 the modem is never searched by itself, the control still works | `test_timer_zero_never_searches_by_itself_and_the_control_still_does` | — | done |
| RAD-17 | The search control does nothing outside the emergency | `test_the_search_control_does_nothing_outside_the_emergency` | — | done |
| RAD-18 | With the modem off between searches the processor may sleep; during a search it does not | `test_the_device_may_sleep_while_the_modem_is_off_during_the_emergency` | — | done |
| RAD-19 | A radio message still awaiting its report when the SOS is ended is unconfirmed once the host detaches the radio, and the next radio's report goes to its own message, not to that one | `test_a_message_awaiting_its_report_when_the_sos_ends_is_unconfirmed_and_the_next_radio_reports_its_own` | — | done |

## The emergency mode

Tests in `test/test_emergency_mode/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| EMO-01 | With the mode on every number may be called, also in school time | `test_everybody_may_be_called_in_the_mode_and_in_school_time` | — | done |
| EMO-02 | Everybody may call the device, and the call can be answered | `test_everybody_may_call_the_device_in_the_mode` | — | done |
| EMO-03 | An SMS of a stranger arrives in the mode, and is dropped before it and after it | `test_an_sms_of_a_stranger_arrives_in_the_mode_only` | — | done |
| EMO-30 | A stranger's trigger word is an ordinary text in the mode, and no position is sent | `test_a_position_query_of_a_stranger_is_only_a_text_in_the_mode` | — | done |
| EMO-31 | An SMS may be written to every number in the mode, and before it and after it only to those the parents allow | `test_an_sms_may_be_written_to_every_number_in_the_mode_only` | — | done |
| EMO-32 | An SMS to a stranger that waits for a network when the mode ends still leaves, by SMS | `test_an_sms_to_a_stranger_that_waits_when_the_mode_ends_still_leaves` | — | done |
| EMO-04 | The radio runs and carries messages although the profile does not allow it; it does not start by itself | `test_the_radio_runs_in_the_mode_although_the_parents_did_not_allow_it` | — | done |
| EMO-05 | The radio is switched off and on again without a restart | `test_the_radio_can_be_switched_off_and_on_again_without_a_restart` | — | done |
| EMO-06 | A radio that does not start is told and can be tried again; the mode stays on | `test_a_radio_that_does_not_start_is_told_and_can_be_tried_again` | — | done |
| EMO-07 | With a network the modem stays on | `test_with_a_network_the_modem_stays_on` | — | done |
| EMO-08 | Without a network the modem searches for 90 seconds at once and then every 30 minutes | `test_without_a_network_it_searches_at_once_and_then_every_half_hour` | — | done |
| EMO-09 | Where the parents set `[radio] cellular_retry`, that is the interval | `test_the_parents_interval_counts_where_they_set_one` | — | done |
| EMO-10 | The automatic search can be switched off, a search by hand still goes | `test_the_automatic_search_can_be_switched_off_and_a_search_by_hand_still_goes` | — | done |
| EMO-11 | A network that comes back is found by the next search, and a waiting message arrives | `test_a_network_that_comes_back_is_found_and_brings_the_waiting_message` | — | done |
| EMO-12 | A modem switched off by hand comes back at each search for two minutes only; switched on by hand it stays | `test_a_modem_switched_off_by_hand_comes_back_for_a_visit_only` | — | done |
| EMO-13 | Such a visit is not ended during a call | `test_a_visit_is_not_ended_during_a_call` | — | done |
| EMO-14 | The receiver runs while it is switched on in the mode | `test_the_receiver_runs_while_it_is_switched_on_in_the_mode` | — | done |
| EMO-15 | Wi-Fi is switched off at the beginning and may be switched on again | `test_wifi_is_switched_off_at_the_beginning_and_may_be_switched_on_again` | — | done |
| EMO-16 | Ending it stops the radio and the receiver, switches the modem on, and the parents' rules hold again | `test_the_end_puts_the_parents_rules_back` | — | done |
| EMO-17 | It never ends by itself | `test_it_never_ends_by_itself` | — | done |
| EMO-18 | An SOS in the mode switches the modem and the automatic search on, and its text leaves with the next network; where the parents did not allow the radio it starts none, as without the mode | `test_the_sos_works_in_the_mode_and_its_text_leaves_with_the_next_network` | — | done |
| EMO-19 | An SOS with a network leaves the radio as it is | `test_an_sos_with_a_network_leaves_the_radio_as_it_is` | — | done |
| EMO-20 | Without a network an SOS begins its radio emergency in the mode too, "End SOS" ends it, the modem stays on until the text has left, and then the mode's searches go on | `test_an_sos_without_a_network_begins_and_ends_its_radio_emergency_in_the_mode` | — | done |
| EMO-21 | The choices are written as words and read back; an unknown word is ignored | `test_the_choices_are_words_and_come_back_from_them` | — | done |
| EMO-22 | The mode lasts over a restart with what was chosen, an ended one stays ended, and a device that never used it has no file | `test_it_lasts_over_a_restart_with_what_was_chosen` | — | done |
| EMO-23 | A modem switched off by hand stays off after a restart but for the visits | `test_a_modem_switched_off_by_hand_stays_off_after_a_restart_but_for_the_visits` | — | done |
| EMO-24 | A card that refuses the file is asked again, and the file is not written over | `test_a_card_that_refuses_the_file_is_asked_again` | — | done |
| EMO-25 | A listing that is empty or leaves the file out once does not lose the mode | `test_a_listing_that_leaves_the_file_out_once_does_not_lose_the_mode` | — | done |
| EMO-26 | A write the card refuses is tried again | `test_a_write_the_card_refuses_is_tried_again` | — | done |
| EMO-27 | What somebody does at the device counts more than a file not read yet | `test_what_is_done_at_the_device_counts_more_than_a_file_not_read_yet` | — | done |
| EMO-28 | A radio switched on in the mode runs on when an SOS is ended | `test_a_radio_switched_on_in_the_mode_runs_on_when_an_sos_is_ended` | — | done |
| EMO-29 | The radio emergency of an SOS runs on when the mode is switched on or ended during it | `test_the_radio_emergency_of_an_sos_outlasts_the_mode` | — | done |
| EMO-33 | The text of an SOS leaves as early in the mode as without it: with a network, between two searches, at the end of one, with a network lost right after, while the modem switches off, after switching it off by hand | `test_the_text_of_an_sos_leaves_as_early_in_the_mode_as_without_it` | — | done |
| EMO-34 | An SOS while the modem is still switching off gets a search that lasts | `test_an_sos_while_the_modem_switches_off_gets_a_whole_search` | — | done |
| EMO-35 | Ending the mode while the modem is still switching off leaves it on | `test_ending_the_mode_while_the_modem_switches_off_leaves_it_on` | — | done |
| EMO-36 | A search asked for while the modem is still switching off lasts 90 seconds from when it is on again | `test_the_search_after_a_slow_switching_off_lasts_as_long_as_any` | — | done |
| EMO-37 | The end of a visit waits for a text that is being sent, also for the answer to a parent's query that is ready only then | `test_a_text_that_is_being_sent_is_not_cut_off_by_the_end_of_a_visit` | — | done |
| EMO-38 | The modem stays on as long as the text of an SOS waits; it can be switched off by hand, and the text gone it is off between the searches again | `test_the_modem_searches_on_after_an_sos_as_long_as_its_text_waits_and_then_spares_the_battery` | — | done |
| EMO-39 | "Modem off" is kept on the card although the modem is slow to switch off | `test_a_modem_that_is_slow_to_switch_off_is_kept_as_switched_off` | — | done |
| EMO-40 | The file of the mode read during an SOS does not switch the modem or the search off for it | `test_a_file_read_during_an_sos_does_not_switch_the_modem_off_for_it` | — | done |
| EMO-41 | A second SOS switches the modem and the search on, also while the text of the first still waits | `test_a_second_sos_switches_the_modem_on_while_the_text_of_the_first_waits` | — | done |
| EMO-42 | An SOS contact whose number cannot be dialled is logged, does not wait and does not keep the modem on; the others get the text | `test_an_sos_contact_that_cannot_be_dialled_neither_waits_nor_keeps_the_modem_on` | — | done |
| EMO-43 | A text the modem has taken and cannot send without a network prolongs the search by two minutes, that of an SOS until it has left | `test_a_text_the_modem_cannot_send_keeps_it_on_for_a_while_and_that_of_an_sos_until_it_has_left` | — | done |

## One Wi-Fi controller and the parents' page

Tests in `test/test_web_api/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| WEB-01 | Every authenticated request restarts the Wi-Fi idle time | `test_every_authenticated_request_restarts_the_idle_time` | — | done |
| WEB-02 | A request with no or a wrong password does not restart it | `test_a_request_without_the_password_does_not_restart_the_idle_time` | — | done |
| WEB-03 | The login page does not restart it | `test_the_login_page_does_not_restart_the_idle_time` | — | done |
| WEB-04 | A locked-out client does not restart it, even with the right password | `test_a_locked_out_client_does_not_restart_the_idle_time_even_with_the_right_password` | — | done |
| WEB-05 | Without a stored password nothing restarts it | `test_without_a_stored_password_nothing_restarts_the_idle_time` | — | done |
| WEB-06 | The button keeps Wi-Fi on: behind the password and the header, logged, answers with the time left | `test_the_button_keeps_wifi_on_behind_the_password_and_the_header_and_is_logged` | — | done |
| WEB-07 | The page's Wi-Fi state is the one controller's state | `test_the_state_is_the_one_controllers_state` | — | done |
| WEB-08 | A device without Wi-Fi answers and says off | `test_a_device_without_wifi_answers_and_says_off` | — | done |

## The web service on the one controller

Tests in `test/test_runtime/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| WSV-01 | The server runs exactly while the controller says Wi-Fi is up, whoever switched it | `test_the_server_runs_exactly_while_the_one_controller_says_wifi_is_up` | — | done |
| WSV-02 | Silence switches Wi-Fi and the page off after the idle time | `test_silence_switches_wifi_and_the_page_off_after_the_idle_time` | — | done |
| WSV-03 | A parent who keeps using the page is never cut off; a stranger cannot keep it on | `test_a_parent_who_keeps_using_the_page_is_never_cut_off_and_a_stranger_cannot_keep_it_on` | — | done |
| WSV-04 | A link glitch does not stop the server or cut an answer in flight | `test_the_page_keeps_an_answer_going_through_a_link_glitch` | — | done |

## WifiController

Tests in `test/test_wifi_controller/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| WIF-01 | Station mode connects | `test_station_connects` | WF:test_station_connects | done |
| WIF-02 | Station mode tries the next network after a failure or a timeout, then gives up and powers the chip off | `test_station_tries_the_next_network` | WF:test_station_tries_the_next_network_after_a_failure_or_timeout | done |
| WIF-03 | Station mode without networks says so | `test_station_without_networks_says_so` | WF:test_station_without_networks_says_so | done |
| WIF-04 | An access point without a configured password gets a random eight-digit one | `test_access_point_gets_a_random_password` | WF:test_access_point_without_password_gets_a_random_one | done |
| WIF-05 | The random password is padded to eight digits | `test_the_password_is_padded` | WF:test_access_point_password_is_padded_to_eight_digits | done |
| WIF-06 | A configured password is used | `test_a_configured_password_is_used` | WF:test_configured_ap_password_is_used | done |
| WIF-07 | The access point password is forgotten when off | `test_the_password_is_forgotten_when_off` | WF:test_ap_password_is_forgotten_when_off | done |
| WIF-08 | Wi-Fi switches itself off after the idle time | `test_it_switches_itself_off_after_the_idle_time` | WF:test_wifi_switches_itself_off_after_the_idle_time | done |
| WIF-09 | Activity postpones the shutdown | `test_activity_postpones_the_shutdown` | WF:test_activity_postpones_the_shutdown | done |
| WIF-10 | A lost connection is retried | `test_a_lost_connection_is_retried` | WF:test_lost_connection_is_retried | done |
| WIF-11 | An access point that fails to start is reported | `test_an_access_point_failure_is_reported` | WF:test_ap_start_failure_is_reported | done |
| WIF-12 | Requesting off stops | `test_requesting_off_stops` | WF:test_request_off_stops | done |
| WIF-13 | Wi-Fi settings: networks, access point, idle minutes with their limits (the file format is read by the configuration loader, [config-loader.md](core/config-loader.md)) | `test_the_settings_are_validated` | WF:test_config_reads_networks_and_ap, WF:test_config_rejects_short_passwords_and_reports_them, WF:test_config_caps_networks_and_clamps_timeout | done |
| WIF-14 | An access point that stops while it runs is reported as lost | `test_a_lost_access_point_is_reported` | — | done |
| WIF-15 | A lost connection starts again from the first network | `test_a_lost_connection_starts_again_from_the_first_network` | — | done |
| WIF-16 | The idle time starts when the station has connected | `test_the_idle_time_starts_when_the_station_has_connected` | — | done |
| WIF-17 | One reading "not connected" in the Connected phase neither changes the phase nor restarts the network | `test_one_reading_that_is_not_connected_does_not_restart_the_network` | — | done |
| WIF-18 | A link that stays gone for the grace period is reconnected, and the log says why | `test_a_link_that_stays_gone_longer_than_the_bound_is_reconnected` | — | done |
| WIF-19 | A link that comes back inside the grace period logs once and resumes without a trace | `test_a_link_that_comes_back_inside_the_bound_logs_once_and_silently_resumes` | — | done |
| WIF-20 | A flapping link writes at most three opening lines a minute and counts the rest | `test_a_flapping_link_does_not_fill_the_log` | — | done |
| WIF-21 | A new request ends the old grace period | `test_switching_off_in_the_grace_period_leaves_no_grace_behind` | — | done |
| WIF-22 | A connection is logged once, with the link detail (D-86) | `test_the_connection_is_logged_once_with_the_link_detail` | — | done |
| WIF-23 | The radio's own reports are logged once each, in order, in every phase, also after a switch-off | `test_the_radios_own_reports_are_logged_in_order_in_every_phase` | — | done |
| WIF-24 | The switch-off after the idle time is logged; a switch-off by hand adds nothing | `test_switching_itself_off_after_the_idle_time_is_logged` | — | done |
| WIF-25 | The link detail is handed out for the web server's stall line | `test_the_link_detail_is_handed_out_for_other_log_lines` | — | done |

## PowerCoordination

Tests in `test/test_power_coordination/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| POW-01 | The modem sleeps after a quiet minute, once | `test_the_modem_sleeps_after_a_quiet_minute` | EA:test_modem_sleeps_after_a_quiet_minute | done |
| POW-02 | A key press wakes the modem | `test_a_key_press_wakes_the_modem` | EA:test_keypress_wakes_the_modem | done |
| POW-03 | A profile without modem sleep keeps modem and processor awake | `test_no_modem_sleep_keeps_everything_awake` | EA:test_persona_without_modem_sleep_keeps_it_awake | done |
| POW-04 | On external power nothing sleeps, also with a full battery that no longer charges | `test_external_power_keeps_everything_awake` | EA:test_full_battery_on_cable_still_counts_as_external_power | done |
| POW-05 | Running Wi-Fi keeps the processor awake; a failed Wi-Fi does not | `test_running_wifi_keeps_the_processor_awake` | EA:test_running_wifi_keeps_the_cpu_awake | done |
| POW-06 | With cellular off the modem is neither put to sleep nor woken | `test_a_switched_off_modem_is_left_alone` | EA:test_cellular_off_uses_mesh_and_blocks_calls | done |
| POW-07 | The radio chip gets power only while the radio is usable, and the change is logged | `test_the_radio_chip_follows_the_need` | — | done |
| POW-08 | Pending work is a queue with a path or a running search | `test_pending_work` | EA:test_pending_message_wakes_the_modem | done |
| POW-09 | A battery-powered idle device may sleep the processor with the modem asleep | `test_the_processor_may_sleep_when_everything_is_idle` | EA:test_modem_sleeps_after_a_quiet_minute | done |
| POW-10 | The front light toggles with a notice, and can be switched off | `test_the_front_light_toggles` | SC:test_light_tile_switches_the_frontlight, SC:test_locking_switches_the_light_off | done |
| POW-11 | A refused power-off clears the request and says so | `test_a_refused_power_off_is_noticed` | — | done |
| POW-12 | A radio chip that will not switch is not claimed in the log and is tried again | `test_a_radio_chip_that_will_not_switch_is_tried_again` | — | done |
| POW-13 | A call keeps the modem awake | `test_a_call_keeps_the_modem_awake` | — | done |
| POW-14 | A modem without a network does not sleep | `test_a_modem_without_a_network_does_not_sleep` | — | done |
| POW-15 | A front light that will not switch says nothing | `test_a_light_that_will_not_switch_says_nothing` | — | done |
| POW-16 | Battery level, charge state and minutes remaining are read through | `test_the_battery_is_read_through` | — | done |
| POW-17 | A registered modem waits awake for its IMS and sleeps when it comes, or at once on a network for SMS only | `test_the_modem_waits_awake_for_the_ims_and_sleeps_when_it_comes` | — | done |
| POW-18 | Without the IMS the modem sleeps after the bound, and a new registration waits again | `test_without_the_ims_the_modem_sleeps_after_the_bound_and_a_new_registration_waits_again` | — | done |

## AppCore

Tests in `test/test_app_core/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| APP-01 | poll() drains SMS, radio, call events and send failures, advances the searches and the queue, in one pass | `test_poll_drains_everything` | — | done |
| APP-02 | The read-only state offers what the interface draws: network label data, unread count, notice, call state and peer, SOS phase and countdown, school-time end, positioning active, battery, SIM | `test_the_state_offers_what_the_interface_draws` | SC:test_net_screen_explains_sms_only, SC:test_locked_sim_is_named_not_called_no_network, SC:test_status_screen_shows_charging | done |
| APP-03 | A full day: boot, start-up fix, message, calls in and out of school time | `test_a_full_day` | — | done |
| APP-04 | An SOS in school time with the override | `test_an_sos_in_school_time_with_the_override` | — | done |
| APP-05 | A remote query during an SOS | `test_a_remote_query_during_an_sos` | — | done |
| APP-06 | The network dropping and returning | `test_the_network_dropping_and_returning` | — | done |
| APP-07 | The radio starts on request; with cellular off a text still waits and a radio message goes out | `test_the_radio_starts_on_request_and_a_text_still_waits_for_the_network` | — | done |
| APP-08 | Settings the child may change at run time (message vibration, how visible a remote query is) change the profile until restart | `test_run_time_settings_change_the_profile` | SC:test_options_toggle_message_vibration_and_volume, SC:test_status_screen_cycles_command_notice | done |
| APP-09 | The time zone of the profile sets the clock's offset from the epoch, so school time stays on the wall clock across the change of the clocks | `test_the_clock_follows_the_time_zone` | — | done |
| APP-10 | The core contains no sentence: every notice and system entry is a code | `test_the_core_produces_only_codes` | — | done |
| APP-11 | A test pattern can be played on the vibration motor | `test_a_test_pattern_can_be_played` | SC:test_selftest_screen_triggers_vibration_and_light | done |
| APP-12 | A remote query alone is answered without the child noticing: no vibration, receiver off afterwards | `test_a_remote_query_alone_is_answered_without_the_child_noticing` | — | done |
| APP-13 | The trigger word of every language and the profile's extra words trigger the query; anything else is a message | `test_the_trigger_words_come_from_every_language` | — | done |
| APP-14 | Without a known time the zone is left alone | `test_without_a_known_time_the_zone_is_left_alone` | — | done |
| APP-15 | poll() returns the decision on sleeping, and the host's requests (restart, power off, front light) are readable | `test_the_host_gets_the_decision_and_the_requests` | — | done |
| APP-16 | Wi-Fi stays on while it is used, switches itself off afterwards, and keeps the processor awake meanwhile | `test_wifi_stays_on_while_it_is_used` | — | done |
| APP-17 | The position page and the test page each hold the receiver; one closing does not take it from the other | `test_the_position_page_and_the_test_page_hold_the_receiver` | — | done |
| APP-20 | A stored time (a message's) is shown on the wall clock of the clock's zone; epoch 0 is not known | `test_a_stored_time_is_shown_on_the_wall_clock_of_the_zone` | — | done |
| APP-21 | The state tells how the SOS search goes (seconds since the press, whether there is a position and how accurate it is) and to whom the text goes, also after it was sent | `test_the_state_tells_how_the_sos_search_is_going_and_to_whom` | — | done |
| APP-18 | The radio's contacts are listed; without a radio there are none | `test_radio_contacts_are_listed` | — | done |
| APP-19 | The state has the wall clock as numbers (year, month, day, weekday from Sunday, minute of the day) in the clock's zone, and nothing when the time is unknown | `test_the_state_has_the_wall_clock_as_numbers` | — | done |
| APP-22 | The state has what somebody needs to join the Wi-Fi: the network, the access point's password (only while the access point runs), the address and the seconds until it switches itself off | `test_the_state_tells_what_somebody_needs_to_join_the_wifi` | — | done |
| APP-23 | The interface language changes at once through one entry point, which refuses a code no catalog has, keeps the code in the profile, and leaves the SMS language alone | `test_the_interface_language_changes_at_once_and_the_sms_language_stays` | — | done |
| APP-24 | A language in the profile is applied at start | `test_a_language_in_the_profile_is_applied_at_start` | — | done |
| APP-25 | The state has the Unix time (0 while unknown) and the uptime, to measure ages and idle times against | `test_the_state_has_the_time_to_measure_ages_against_and_what_the_radio_says` | — | done |
| APP-26 | The state tells whether calls are possible: ready, SMS only, or IMS missing | `test_the_state_tells_whether_calls_are_possible` | — | done |
| APP-27 | The clock may be set by hand only after three minutes without a time, never once a source has told it (D-92) | `test_the_clock_may_be_set_only_after_minutes_without_a_time` | — | done |
| APP-28 | A time set by hand is the wall clock time of the device's zone, in summer and in winter | `test_a_time_set_by_hand_is_the_wall_clock_in_summer_and_in_winter` | — | done |
| APP-29 | A time set by hand may be corrected until a source tells the time | `test_a_time_set_by_hand_may_be_corrected_until_a_source_tells_it` | — | done |
| APP-30 | School time follows a clock set by hand | `test_school_time_follows_a_clock_set_by_hand` | — | done |

## The voice recorder (an app, D-77)

Not part of the core: an app built into the firmware behind `apps::Services` ([apps/recorder.md](apps/recorder.md)). Its rules are listed here because they are the phone's rules applied to it. Tests in `test/test_recorder/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| REC-01 | A minute's recording ends after a minute and is a complete WAV file | `test_a_recording_takes_a_minute_and_is_a_complete_wav_file` | — | done |
| REC-02 | The card is written in pieces, not at every pass of the loop | `test_the_card_is_written_in_pieces_not_at_every_pass` | — | done |
| REC-03 | Each press adds a minute | `test_each_press_adds_a_minute` | — | done |
| REC-04 | A nonstop recording runs past the minute until it is stopped | `test_a_recording_until_stopped_runs_past_the_minute_until_stopped` | — | done |
| REC-05 | A long recording goes to files of ten minutes without a gap | `test_a_long_recording_goes_to_files_of_ten_minutes_without_a_gap` | — | done |
| REC-06 | A nonstop recording ends at the parents' longest | `test_a_recording_until_stopped_ends_at_the_parents_longest` | — | done |
| REC-07 | A call ends a recording and keeps what was recorded | `test_a_call_ends_a_recording_and_keeps_what_was_recorded` | — | done |
| REC-08 | Nothing starts during a call or school time | `test_nothing_starts_during_a_call_or_school_time` | — | done |
| REC-09 | School time ends a recording | `test_school_time_ends_a_recording` | — | done |
| REC-10 | A weak battery refuses a start and ends a recording, unless the cable is in | `test_a_weak_battery_refuses_a_start_and_ends_a_recording_unless_a_cable_is_in` | — | done |
| REC-11 | A battery between the two lines lets a recording run on | `test_a_battery_between_the_two_lines_lets_a_recording_run_on` | — | done |
| REC-12 | A hundred recordings are the most, and nothing is deleted by itself | `test_a_hundred_recordings_are_the_most_and_nothing_is_deleted_by_itself` | — | done |
| REC-13 | A full card refuses a start and ends a recording before the reserve | `test_a_full_card_refuses_a_start_and_ends_a_recording_before_the_reserve` | — | done |
| REC-14 | A card that refuses a write twice, a second apart, ends the recording | `test_a_card_that_refuses_a_write_twice_ends_the_recording` | — | done |
| REC-15 | A codec that does not start leaves no file | `test_a_codec_that_does_not_start_leaves_no_file` | — | done |
| REC-16 | A sound that drops out ends the recording and keeps it | `test_a_sound_that_drops_out_ends_the_recording_and_keeps_it` | — | done |
| REC-17 | Lost samples are counted in the log, not hidden | `test_lost_samples_are_counted_in_the_log_not_hidden` | — | done |
| REC-18 | The names say when; without a clock they are numbered | `test_the_names_say_when_and_without_a_clock_they_are_numbered` | — | done |
| REC-19 | The list has the newest first, with its length | `test_the_list_has_the_newest_first_with_its_length` | — | done |
| REC-20 | A recording cut short by a restart is put right at the next start | `test_a_recording_cut_short_by_a_restart_is_put_right_at_the_next_start` | — | done |
| REC-21 | A playback gives the samples in order and ends by itself | `test_a_playback_gives_the_samples_in_order_and_ends_by_itself` | — | done |
| REC-22 | A call ends a playback, and none starts during one | `test_a_call_ends_a_playback_and_none_starts_during_one` | — | done |
| REC-23 | A file that is not a recording is not played | `test_a_file_that_is_not_a_recording_is_not_played` | — | done |
| REC-24 | A recording is deleted, but not the one that runs | `test_a_recording_is_deleted_but_not_the_one_that_runs` | — | done |
| REC-25 | The folder takes names, never paths | `test_the_folder_takes_names_never_paths` | — | done |
| REC-26 | A write the card refuses once is tried again a second later, and no sample is lost | `test_a_write_the_card_refuses_once_is_tried_again_and_nothing_is_lost` | — | done |
| REC-27 | A delete the card refuses keeps the recording, and the outcome says so (issue 109) | `test_a_delete_the_card_refuses_keeps_the_recording_and_says_so` | — | done |
| REC-28 | A playback starts loud, and its volume goes from 0 to 7 like a call's, at once and kept for the next | `test_a_playback_starts_loud_and_its_volume_goes_from_0_to_7_like_a_call` | — | done |
| REC-29 | A read the card refuses during a playback is tried again, and no sample is skipped | `test_a_read_the_card_refuses_during_a_playback_is_tried_again_and_nothing_is_skipped` | — | done |
| REC-30 | A card that stays silent ends a playback after about two seconds | `test_a_card_that_stays_silent_ends_the_playback_after_two_seconds` | — | done |

## The book reader (an app, D-83)

Not part of the core: an app built into the firmware behind `apps::Services` ([apps/reader.md](apps/reader.md)). Its rules are listed here because they are the phone's rules applied to it; the archive, the text and the typesetting have suites of their own (`test_reader_archive`, `test_reader_text`, `test_reader_layout`). Tests in `test/test_reader/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| RDR-01 | The books folder takes names of any language, never a path | `test_the_books_folder_takes_unicode_names_but_never_a_path` | — | done |
| RDR-02 | A books folder lists and reads such names, and nothing outside it | `test_a_unicode_folder_reads_and_lists_such_names` | — | done |
| RDR-03 | The shelf lists books only, by their titles | `test_the_shelf_lists_books_only_and_sorts_by_title` | — | done |
| RDR-04 | Titles are found one a pass and kept on the card | `test_titles_are_found_one_a_pass_and_kept` | — | done |
| RDR-05 | A file replaced by another of the same name starts at the beginning | `test_a_replaced_file_forgets_its_place` | — | done |
| RDR-06 | A damaged state file is ignored | `test_a_damaged_state_file_is_ignored` | — | done |
| RDR-07 | A long text file is read in parts that lose nothing | `test_a_long_text_file_is_read_in_parts_that_lose_nothing` | — | done |
| RDR-08 | Pages turn through the chapters, and stop at both ends | `test_pages_turn_through_the_chapters_of_an_epub` | — | done |
| RDR-09 | Going back into a chapter shows its last page | `test_going_back_into_a_chapter_shows_its_last_page` | — | done |
| RDR-10 | The place is kept when the page is left and after a restart | `test_the_place_is_kept_when_the_page_is_left_and_on_another_reader` | — | done |
| RDR-11 | The place is saved every minute while reading, not at every page | `test_the_place_is_saved_every_minute_while_reading` | — | done |
| RDR-12 | A larger text keeps the place | `test_a_larger_text_keeps_the_place` | — | done |
| RDR-13 | School time closes the book and refuses one | `test_school_time_closes_the_book_and_refuses_one` | — | done |
| RDR-14 | A book that cannot be read says why and leaves the shelf as it was | `test_books_that_cannot_be_read_say_why_and_leave_the_shelf` | — | done |
| RDR-15 | A state file the card does not give is never written over, and its places come back | `test_a_state_file_that_cannot_be_read_is_never_written_over` | — | done |
| RDR-16 | A refused save or listing loses no place and no size while the device runs | `test_a_refused_save_loses_nothing_while_the_device_runs` | — | done |
| RDR-17 | An EPUB is marked on the card before it is opened for its title | `test_an_epub_is_marked_on_the_card_before_it_is_opened_for_its_title` | — | done |
| RDR-18 | A UTF-16 text file is read in parts that lose nothing | `test_a_long_utf16_text_file_is_read_in_parts_that_lose_nothing` | — | done |
| RDR-19 | A chapter that cannot be read is passed over and the book's page says so until the next turn; a card that does not answer keeps the page | `test_a_chapter_that_cannot_be_read_is_passed_over_with_a_notice` | — | done |
| RDR-20 | A short listing costs no place: the state file is asked for itself, and a book a listing misses keeps its line, a refused size too, until three listings in a row left it out | `test_a_short_listing_costs_no_place` | — | done |
| RDR-21 | A state file that never reads is logged once and written anew after three visits | `test_a_state_file_that_never_reads_is_written_anew_after_some_visits` | — | done |
| RDR-22 | A novel in one XHTML file reads through in parts, the contents naming it once, one log line with its times per chapter | `test_a_novel_in_one_file_reads_through_in_parts` | — | done |
| RDR-23 | A place far into a long chapter is reached over several passes of the loop, a turn and a new size waiting meanwhile; a card that stops answering closes the book with the reason | `test_a_place_far_into_a_long_chapter_is_reached_over_several_passes` | — | done |
| RDR-24 | A state file the card hides at a start (not listed, no size, no text) is asked for again before the first save writes; its places stay through later saves, beside the visit's own reading and size | `test_a_state_file_the_card_hides_at_a_start_is_asked_for_again_before_it_is_written` | — | done |
| RDR-25 | A book that cannot be read from its place or from its start is closed with the reason after a bounded number of passes, the strongest reason met while it was opened | `test_a_book_that_cannot_be_read_from_its_place_or_its_start_is_closed` | — | done |
| RDR-26 | Damaged chapters are passed over with bounded work a pass of the loop: the rest of a damaged chapter without reading, many damaged chapters a step a pass | `test_damaged_chapters_are_passed_over_with_bounded_work_a_call` | — | done |
| RDR-27 | A book opened in a visit that found the state file only at its first save keeps the file's place until the visit reads past it; a write refused then keeps the visit's reading | `test_a_place_the_late_state_file_has_further_on_is_kept` | — | done |
| RDR-28 | The title looked for while the late state file is taken goes to its own book | `test_a_title_looked_for_while_the_late_state_file_is_taken_goes_to_its_book` | — | done |
| RDR-30 | Of books with the same title, case aside, one whose file is not named after it is shown by its file's name, and books whose names are still the same say their title and file name; a title of its own is shown as it is | `test_books_with_the_same_title_say_their_file_names` | — | done |
| RDR-29 | The reader says it runs from the start of its page, before the shelf's scan, to its end, so the crash lock covers the scan; its chapter line says the room left on the loop's stack | `test_the_reader_says_when_it_runs_and_the_room_on_the_stack` | — | done |
| RDR-31 | How far a book is read counts the chapters before the one shown, wherever it is reached from, and rises page by page in every chapter | `test_the_progress_counts_the_chapters_before_and_rises_in_every_chapter` | — | done |
| RDR-32 | The small text size has its lines two pixels further apart than its font, the other sizes as their fonts have them | `test_the_small_size_has_its_lines_two_pixels_further_apart` | — | done |


## Books from the parents' page (D-84)

The parents' page sends a book to the reader's folder in pieces ([web/web-interface.md](web/web-interface.md), rule 8). Tests in `test/test_web_books/`.

| Id | Behaviour | Test | Previous | Status |
|---|---|---|---|---|
| BUP-01 | A book arrives in pieces and is on the shelf only when complete, under its own name | `test_a_book_arrives_in_pieces_and_gets_its_name` | — | done |
| BUP-02 | A name with umlauts and blanks is taken | `test_a_name_with_umlauts_and_blanks_is_taken` | — | done |
| BUP-03 | A name that is a path or not a book is refused and nothing is written | `test_names_that_are_paths_or_not_books_are_refused` | — | done |
| BUP-04 | The free space is checked before anything is written | `test_the_space_is_checked_before_anything_is_written` | — | done |
| BUP-05 | Sizes out of range are refused | `test_sizes_out_of_range_are_refused` | — | done |
| BUP-06 | A lost answer is resumed from what arrived, nothing doubled | `test_a_lost_answer_is_resumed_from_what_arrived` | — | done |
| BUP-07 | A damaged book is not kept and the old one stays | `test_a_damaged_book_is_not_kept` | — | done |
| BUP-08 | A new upload drops the unfinished one | `test_a_new_upload_drops_the_unfinished_one` | — | done |
| BUP-09 | A failing card leaves the books as they were | `test_a_failing_card_leaves_the_books_as_they_were` | — | done |
| BUP-10 | A book is deleted only in the books folder | `test_a_book_is_deleted_only_in_the_books_folder` | — | done |
| BUP-11 | The list shows only books, sorted, and says when it is not all | `test_the_list_shows_only_books_sorted` | — | done |
| BUP-12 | The book routes need the password and the header | `test_the_book_routes_need_the_password_and_the_header` | — | done |
| BUP-13 | A book with the longest name, and the leftover a Mac writes next to it, are listed, fetched and deleted in the Files tab | `test_a_book_with_the_longest_name_works_in_the_files_tab` | — | done |
| BUP-14 | A folder list too long for one answer comes in pieces that hold every file once | `test_a_long_folder_list_comes_in_pieces` | — | done |
| BUP-15 | Mac leftovers in the books folder are seen and removed, never taken for books | `test_mac_leftovers_in_the_books_folder_are_seen_and_removed_but_never_books` | — | done |
| BUP-16 | The last piece sent again after a lost answer is done, logged once, and ends with a new upload or a delete | `test_the_last_piece_again_after_a_lost_answer_is_done` | — | done |
| BUP-17 | A book deleted while another is sent leaves that upload under its own name | `test_a_delete_during_an_upload_leaves_the_upload_alone` | — | done |
| BUP-18 | The scratch file of an unfinished upload counts as free space | `test_a_stale_scratch_file_counts_as_free` | — | done |
| BUP-19 | Replacing a book on the card keeps the old one or the new one through refused renames and a power loss | `test_replacing_a_book_on_the_card_never_loses_both` | — | done |
| BUP-20 | An old book the card would not let back is on the books list again at the next list, after a remount too, without a restart | `test_a_book_the_card_would_not_let_back_is_on_the_list_again_without_a_restart` | — | done |
| BUP-21 | A file deleted between two pieces of a folder list hides no other file | `test_a_file_deleted_between_two_pieces_hides_no_other` | — | done |

## Not ported

| Previous | Why |
|---|---|
| EA:test_save_mode_switches_cellular_off_with_a_timed_probe | Save mode (radio only, cellular and Wi-Fi off), the cell probe that belongs to it and its rules (Wi-Fi refused in save mode) are removed from version 4.0: they need the LoRa radio, which 4.0 does not have. They come back with the radio project, where an emergency radio mode switches battery saving on implicitly. |
| EA:test_persona_and_warnings_reach_the_log | Parsing persona.json and whitelist.txt and logging their warnings belongs to the configuration package. The core receives a finished profile. |
| SC (all UI screen tests) | Screens, soft keys, status bar, tile layout, lock screen, compose, number pad, wifi tiles, clock and test pages are user-interface work. The behaviours they exercised in the application are listed above; the stack rules are in docs/ui/ui-framework.md. |
| SC:test_motion_* | The motion sensor is a capability the screen uses directly; the application core does not wrap it. |
| WF:test_broken_json_is_survivable | WLAN configuration file parsing is the configuration package. |
| WF:test_cpu_does_not_sleep_while_wifi_runs | Already covered by the power-policy tests; the core only passes the Wi-Fi state in (see Power coordination). |
| test_web_server | The web server is not part of the application core; it has its own tests in `test/test_web_server/` ([web-interface.md](web/web-interface.md)). |
