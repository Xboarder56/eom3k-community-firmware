#include <unity.h>

static int add(int a, int b) {
    return a + b;
}

void setUp(void) {
}
void tearDown(void) {
}

void test_add(void) {
    TEST_ASSERT_EQUAL_INT(3, add(1, 2));
}

// test_phone_link.c
void test_input_gate_turn_before_a_stop_does_not_count(void);
void test_input_gate_turn_read_with_the_stop_button_does_not_count(void);
void test_input_gate_a_whole_push_is_ignored(void);
void test_input_gate_a_lost_release_does_not_reach_the_next_push(void);
void test_input_gate_stop_always_counts(void);
void test_input_gate_a_push_under_way_at_a_stop_is_ignored(void);
void test_input_gate_stop_held_across_a_stop_counts(void);
void test_phone_frame_size(void);
void test_phone_frame_encode_vectors(void);
void test_phone_frame_decode_vectors(void);
void test_phone_frame_round_trip_every_mtu(void);
void test_phone_frame_reset_frees_a_message_in_progress(void);
void test_phone_info_vectors(void);
void test_phone_live_vectors(void);
void test_phone_live_write_vectors(void);
void test_phone_advertising_vectors(void);
void test_phone_uuids_match_the_vectors(void);
void test_phone_lease_vectors(void);
void test_phone_lease_time_is_held_to_its_range(void);
void test_phone_lease_not_connected_never_stops(void);
void test_phone_lease_stops_once(void);
void test_phone_lease_old_counters_do_not_end_a_new_setmotor(void);
void test_phone_error_texts_match_the_vectors(void);
void test_phone_command_allow_list(void);
void test_phone_stop_access_vectors(void);
void test_phone_store_full_refuses_phones_and_trims_for_toys(void);
void test_phone_toy_trim_picks_the_oldest_unconnected_toy(void);
void test_phone_toy_trim_never_picks_a_phone(void);
void test_phone_gate_connect(void);
void test_phone_gate_security_timer(void);
void test_phone_gate_after_encryption(void);
void test_phone_gate_refuses_a_new_pairing_with_a_listed_identity(void);
void test_phone_store_guard(void);
void test_phone_store_delete_guard(void);
void test_phone_addr_eq(void);
// end of test_phone_link.c

// test_update_feed.c
void test_update_feed_reads_the_image_url_of_a_real_feed(void);
void test_update_feed_skips_members_of_the_wrong_type(void);
void test_update_feed_version_and_date_only_as_strings(void);
void test_update_feed_length_is_capped_before_allocating(void);
void test_update_feed_version_text(void);
void test_update_feed_channel(void);
void test_update_feed_only_status_200_is_the_file(void);
void test_update_feed_deep_nesting_is_refused_before_parsing(void);
// end of test_update_feed.c

// test_ble_tx_retry.c
void test_ble_tx_sent(void);
void test_ble_tx_out_of_memory_and_busy_are_retried(void);
void test_ble_tx_retries_slow_down(void);
void test_ble_tx_not_connected_and_other_errors_are_not_retried(void);
// end of test_ble_tx_retry.c
// test_ble_tx_queue.c
void test_ble_tx_queue_command_names(void);
void test_ble_tx_queue_newest_of_a_kind_waits(void);
void test_ble_tx_queue_two_motors_both_get_their_stop(void);
void test_ble_tx_queue_every_kind_gets_its_turn(void);
void test_ble_tx_queue_last_written_is_last_sent(void);
void test_ble_tx_queue_characteristic_and_response_are_part_of_the_kind(void);
void test_ble_tx_queue_full_drops_the_oldest(void);
void test_ble_tx_queue_retry_keeps_the_place_and_counts_per_frame(void);
void test_ble_tx_queue_newer_write_while_one_is_being_sent(void);
void test_ble_tx_queue_lengths(void);
void test_ble_tx_queue_random_order(void);
// end of test_ble_tx_queue.c

// test_wifi_backoff.c
void test_wifi_backoff_starts_at_5_s_and_doubles(void);
void test_wifi_backoff_stays_at_60_s(void);
void test_wifi_backoff_never_shrinks(void);
// end of test_wifi_backoff.c

// test_wifi_join.c
void test_wifi_join_a_full_name_and_key_are_copied_whole(void);
void test_wifi_join_shorter_texts_are_followed_by_zeros(void);
void test_wifi_join_tells_a_wrong_password_from_a_missing_network(void);
void test_wifi_join_the_most_telling_failure_stands(void);
// end of test_wifi_join.c

// test_wifi_level.c
void test_wifi_level_four_levels(void);
void test_wifi_level_does_not_flicker_at_a_limit(void);
// end of test_wifi_level.c

// test_https_setup.c
void test_https_setup_ports(void);
void test_https_setup_knows_a_certificate_and_a_key(void);
void test_https_setup_refuses_ssl_without_its_files(void);
// end of test_https_setup.c

// test_http_server.c
void test_http_server_ssl_without_usable_files_starts_nothing(void);
void test_http_server_ssl_start_failing_starts_nothing(void);
void test_http_server_ports(void);
void test_http_server_task_is_on_core_0(void);
void test_http_server_says_while_it_is_being_stopped(void);
void test_http_server_ssl_files_by_name(void);
// end of test_http_server.c

// test_plugin_title.c
void test_plugin_title(void);

// test_plugin_list.c
void test_plugin_list_reads(void);
void test_plugin_list_cut_short(void);
void test_plugin_list_broken(void);
void test_plugin_list_limits(void);
void test_plugin_list_random_damage(void);
void test_plugin_version_order(void);
void test_plugin_firmware_fits(void);
void test_plugin_permissions_new(void);

// test_plugin_install.c
void test_plugin_install_places(void);
void test_plugin_install_failures_keep_the_old_file(void);
void test_plugin_install_power_cut_in_a_folder(void);
void test_plugin_install_power_cut_flat_file(void);
void test_plugin_install_power_cut_new_plugin(void);
void test_plugin_install_power_cut_beside_an_old_removal(void);
void test_plugin_install_restore_leaves_the_rest(void);

// test_plugin_update.c
void test_plugin_update_offers(void);
void test_plugin_update_list_failures(void);
void test_plugin_update_runs_on_one_connection(void);
void test_plugin_update_wrong_files_are_passed_over(void);
void test_plugin_update_the_files_own_permissions_decide(void);
void test_plugin_update_the_files_own_warning_decides(void);
void test_plugin_update_stops_when_the_connection_goes(void);
void test_plugin_update_without_the_card(void);

// test_plugin_about.c
void test_plugin_about_found(void);
void test_plugin_about_none(void);
void test_plugin_about_reads_no_further(void);
void test_plugin_about_warning_id(void);

// test_menu_history.c
void test_menu_history_back_from_slot_0_wraps_to_the_last(void);
void test_menu_history_forward_wraps_to_slot_0(void);
void test_menu_history_back_then_forward_is_the_same_slot(void);
// end of test_menu_history.c

// test_file_search.c
void test_file_contains(void);
// test_json_scan.c
void test_json_depth_of_ordinary_commands(void);
void test_json_depth_ignores_brackets_inside_strings(void);
void test_json_depth_of_a_frame_full_of_brackets(void);
void test_json_depth_counts_the_deepest_point_not_the_total(void);
void test_json_check_accepts_well_formed_json(void);
void test_json_scan_member_finds_a_top_level_stop(void);
void test_json_scan_member_is_not_fooled(void);
void test_json_check_refuses_broken_json(void);
void test_json_check_numbers_follow_the_grammar(void);
void test_json_check_numbers_no_longer_than_the_parser_reads(void);
void test_json_check_surrogate_pairs_must_be_whole(void);
void test_json_check_copies_top_level_strings(void);
void test_json_check_copies_only_plain_top_level_string_values(void);
void test_json_check_capture_survives_broken_input(void);
void test_json_check_can_require_an_object(void);
void test_json_check_stops_at_its_depth_limit(void);
void test_json_check_tracks_objects_and_arrays_at_every_depth(void);
void test_json_check_stays_failed(void);
void test_json_values_of_ordinary_commands(void);
void test_json_values_ignore_commas_and_brackets_inside_strings(void);
void test_json_values_are_an_upper_bound_for_a_full_config_set(void);
void test_json_values_of_a_frame_full_of_values(void);
// end of test_json_scan.c
// test_json_print.c
void test_json_print_is_what_cjson_prints(void);
void test_json_print_counts_exactly(void);
void test_json_print_longer_than_counted(void);
// end of test_json_print.c
// test_json_text.c
void test_json_text_is_what_cjson_prints(void);
void test_json_text_the_largest_numbers(void);
void test_json_text_a_value_without_its_name(void);
void test_json_text_leaves_room_in_front(void);
void test_json_text_never_writes_past_its_room(void);
void test_json_text_a_value_that_grows_meanwhile(void);
// end of test_json_text.c
// test_json_const.c
void test_json_const_refers_to_texts_in_flash(void);
void test_json_const_copies_everything_else(void);
void test_json_const_adds_what_cjson_adds(void);
// end of test_json_const.c

// test_redact.c
void test_redact_config_get_prints_stars(void);
void test_redact_every_occurrence(void);
void test_redact_short_password_gets_as_many_stars_as_it_had(void);
void test_redact_without_a_password_changes_nothing(void);
void test_redact_config_list_hides_the_member_whatever_it_holds(void);
void test_redact_member_with_escaped_quotes(void);
void test_redact_member_cut_off_by_the_size_limit(void);
void test_redact_other_members_are_left_alone(void);
void test_redact_password_cut_off_by_the_size_limit(void);
void test_redact_mentions_secret_in_any_form(void);
// end of test_redact.c

// test_config_schema.c
void test_schema_lists_every_setting_once(void);
void test_schema_types_and_defaults_come_from_the_list(void);
void test_schema_opt_in_calibration_settings_default_off(void);
void test_schema_storage_matches_the_config_struct(void);
void test_schema_takes_only_values_that_fit_the_setting(void);
void test_schema_members_that_are_no_settings(void);
void test_schema_units_come_from_the_key(void);
void test_schema_only_the_wifi_password_is_secret(void);
void test_schema_every_help_text_belongs_to_a_setting(void);
void test_schema_no_help_text_is_left_out(void);
void test_schema_json_for_each_type(void);
void test_schema_only_the_remote_console_switch_is_local_only(void);
void test_schema_hides_only_the_two_console_settings(void);
void test_pattern_waves_between_min_and_max(void);
void test_pattern_stops_at_the_limit_and_starts_over(void);
void test_pattern_keeps_min_and_max_in_order(void);
// test_waveform_modes.c
void test_waveform_speeds_stay_between_min_and_max(void);
void test_waveform_min_above_max_holds_max(void);
void test_waveform_ramp_time_0_is_full_height_at_once(void);
void test_waveform_odd_ticks_give_finite_speeds(void);
void test_waveform_staircase_goes_four_up_one_back(void);
void test_waveform_heartbeat_pulses_at_the_top_of_the_ramp(void);
void test_waveform_heartbeat_is_slow_at_the_bottom_of_the_ramp(void);
void test_waveform_surge_gaps_and_bursts_within_their_ranges(void);
void test_waveform_150_s_means_match_the_research(void);
void test_waveform_controllers_start_again_from_scratch(void);
void test_waveform_controllers_switched_while_running_stay_in_range(void);
void test_sd_jobs_run_in_order(void);
void test_sd_jobs_latest_content_wins_while_waiting(void);
void test_sd_jobs_a_file_being_written_is_not_replaced(void);
void test_sd_jobs_full_queue_refuses_new_files_only(void);
void test_file_replace_writes_and_replaces(void);
void test_file_replace_cut_states_read_old_or_new(void);
void test_file_replace_refuses_bad_arguments(void);
void test_bmp_mono_header(void);
void test_bmp_mono_pixels_land_upright(void);
void test_schema_remote_console_is_off_unless_set(void);
void test_schema_json_never_shows_a_value_for_the_password(void);
void test_schema_json_names_enum_values_only_when_they_fit_the_range(void);
void test_schema_json_help_is_included_and_escaped(void);
void test_schema_json_reports_a_buffer_that_is_too_small(void);
void test_schema_every_setting_fits_one_page_with_its_help(void);
void test_schema_writes_the_values_of_the_settings(void);
void test_schema_restart_flag_only_on_settings_read_at_start_up(void);
void test_restart_changes_list_only_changed_restart_settings(void);
void test_restart_fingerprint_reads_the_value_not_the_storage(void);
// end of test_config_schema.c

// test_pressure_fault.c
void test_pressure_fault_values(void);
void test_pressure_fault_single_fault_is_skipped_only(void);
void test_pressure_fault_trips_after_300_ms_at_the_usual_rate(void);
void test_pressure_fault_trip_time_does_not_depend_on_the_rate(void);
void test_pressure_fault_a_long_step_alone_does_not_trip(void);
void test_pressure_fault_good_reading_restarts_the_count(void);
void test_pressure_fault_recovers_after_a_second_of_good_readings(void);
void test_pressure_fault_survives_the_clock_wrapping(void);

// test_stop_latch.c
void test_stop_latch_starts_clear_and_allows_plugins(void);
void test_stop_latch_refuses_plugins_and_logs_once_per_stop(void);
void test_stop_latch_repeated_stops_stay_latched(void);
void test_stop_latch_device_input_clears_it(void);
void test_stop_latch_knob_without_a_turn_does_not_clear_it(void);
void test_stop_latch_locked_buttons_do_not_clear_it(void);
void test_stop_latch_stop_button_never_clears_it(void);
void test_stop_latch_set_mode_clears_only_for_automatic_or_plugin(void);
void test_stop_latch_set_motor_clears_only_above_zero(void);
void test_stop_latch_settings_and_stop_never_clear_it(void);
void test_stop_latch_input_while_clear_changes_nothing(void);
void test_stop_latch_clears_then_latches_again(void);
void test_stop_latch_input_names(void);
// end of test_stop_latch.c

// test_control_report.c
void test_report_denial_reason_names(void);
void test_report_control_state_names(void);
void test_report_cooldown_left_counts_down(void);
void test_report_cooldown_left_without_any_cooldown(void);
void test_report_cooldown_started_just_after_the_sample_time(void);
void test_report_cooldown_left_across_the_clock_wrap(void);
void test_report_cooldown_left_of_a_very_long_cooldown(void);
// end of test_control_report.c

// test_firmware_image.c
void test_firmware_image_takes_our_builds(void);
void test_firmware_image_refuses_other_files(void);
void test_firmware_image_refuses_other_projects(void);
void test_firmware_image_size_must_be_exact(void);
void test_firmware_image_partition_limit(void);
void test_firmware_image_follows_the_file(void);
void test_firmware_check_codes(void);

// test_firmware_update.c
void test_firmware_update_upload(void);
void test_firmware_update_erase_steps_of_the_real_flash(void);
void test_firmware_update_connection_lost_at_every_piece(void);
void test_firmware_update_power_cut_at_every_step(void);
void test_firmware_update_flash_errors(void);
void test_firmware_update_damaged_on_the_way(void);
void test_firmware_update_order_and_repeats(void);
void test_firmware_update_two_clients(void);
void test_firmware_update_refusals(void);
void test_firmware_update_things_that_happen_while_it_prepares(void);
void test_firmware_update_online(void);
void test_firmware_update_from_another_page(void);

// test_update_address.c
void test_update_address_config_set_from_another_page(void);
void test_update_address_config_set_from_the_own_page(void);
void test_update_address_has_no_old_name(void);
void test_update_address_plugins_never(void);

// test_web_origin.c
void test_web_origin_host_of_the_request(void);
void test_web_origin_ports(void);
void test_web_origin_behind_a_proxy(void);
void test_web_origin_ipv6(void);
void test_web_origin_own_address_whatever_host_says(void);
void test_web_origin_malformed(void);
void test_web_origin_no_header(void);

// test_deflate.c
void test_deflate_unpacks_to_what_was_packed(void);
void test_deflate_packs_a_recording_to_less_than_half(void);
void test_deflate_says_when_it_does_not_fit_and_writes_nothing_past_the_room(void);

// test_log_reader.c
void test_log_reader_reads_a_file_in_order_and_closes_it_at_its_end(void);
void test_log_reader_gives_what_is_asked_for_whatever_came_before(void);
void test_log_reader_errors_leave_nothing_open(void);
void test_log_reader_is_idle_two_seconds_after_the_last_piece(void);

// test_transfer.c
void test_transfer_plugin_names(void);
void test_transfer_log_names(void);
void test_transfer_crc32_is_the_zlib_one(void);
void test_base64_known_values(void);
void test_base64_every_byte_value_and_length(void);
void test_base64_refuses_what_is_not_base64(void);
void test_transfer_upload_in_any_piece_size(void);
void test_transfer_upload_checks_at_the_end(void);
void test_transfer_upload_refuses_bad_content_at_once(void);
void test_transfer_upload_refuses_members_twice(void);
void test_transfer_upload_permissions(void);
void test_transfer_upload_order_and_sizes(void);
void test_transfer_limits_fit_the_frame(void);
// end of test_transfer.c

// test_console_policy.c
void test_console_policy_allows_the_read_only_commands(void);
void test_console_policy_refuses_every_other_command(void);
void test_console_policy_refuses_wrong_arguments(void);
void test_console_policy_refuses_output_to_a_file(void);
void test_console_policy_keeps_paths_on_the_card(void);
void test_console_policy_empty_and_odd_input(void);
void test_console_policy_list_matches_the_table(void);
void test_console_policy_names_the_file_of_cat(void);
void test_console_policy_refuses_the_history_file(void);
void test_console_history_skips_the_wifi_key(void);
void test_console_printable_keeps_text_and_line_ends(void);
void test_console_private_key_text_is_recognised(void);
void test_console_sanitize_keeps_good_utf8(void);
void test_console_sanitize_replaces_what_is_not_utf8(void);
// end of test_console_policy.c

// test_web_ui_http.c
void test_web_ui_gzip_crc_is_read_from_the_trailer(void);
void test_web_ui_gzip_crc_refuses_what_is_not_gzip(void);
void test_web_ui_etag_format(void);
void test_web_ui_etag_is_always_a_valid_header(void);
void test_web_ui_etag_needs_room(void);
void test_web_ui_if_none_match_single_and_weak(void);
void test_web_ui_if_none_match_lists_and_star(void);
void test_web_ui_if_none_match_odd_input(void);
void test_web_ui_route_plain_get_gets_the_page(void);
void test_web_ui_route_handshake_and_frames_do_not(void);
void test_web_ui_head_for_the_page(void);
void test_web_ui_head_not_modified_has_no_body_headers(void);
void test_web_ui_head_needs_room(void);
void test_web_ui_send_all_sends_everything_in_slices(void);
void test_web_ui_send_all_stalled_peer_ends_at_the_deadline(void);
void test_web_ui_send_all_slow_peer_ends_at_the_deadline(void);
void test_web_ui_send_all_never_writes_after_the_deadline(void);
void test_web_ui_send_all_errors(void);
void test_web_ui_send_all_a_write_taking_nothing_fails(void);
void test_web_ui_send_all_alone_takes_the_longer_time(void);
void test_web_ui_send_all_alone_ends_at_the_longer_deadline(void);
void test_web_ui_send_all_somebody_before_the_deadline_waits_as_before(void);
void test_web_ui_send_all_somebody_after_the_deadline_ends_the_load_at_once(void);
void test_web_ui_send_all_no_write_once_somebody_has_come(void);
void test_web_ui_send_all_not_alone_once_is_for_the_rest_of_the_load(void);
void test_web_ui_send_all_the_longer_time_changes_nothing_on_a_good_link(void);
// end of test_web_ui_http.c

// test_recording_csv.c
void test_header_is_unchanged(void);
void test_row_without_events(void);
void test_row_calibration_marker(void);
void test_row_series_marker(void);
void test_row_user_stop_marker(void);
void test_row_recording_start_event(void);
void test_ring_write_csv_first_tags_only_the_first_row(void);
void test_ring_write_csv_says_the_pulses(void);
void test_detection_reports_its_source(void);
void test_detection_lowest_min_peaks_needs_a_series(void);
void test_detection_highest_min_peaks_still_reports(void);
void test_detection_boost_ends_with_a_lasting_rise_in_every_mode(void);
void test_detection_boost_ends_also_during_a_rhythm(void);
void test_detection_boost_is_back_for_the_next_clench(void);
void test_detection_boost_in_auto_is_the_state(void);
void test_scale_is_one_without_a_calibration(void);
void test_scale_is_clench_over_reference_rounded(void);
void test_scale_is_held_to_half_and_double(void);
void test_scale_one_leaves_every_value_exactly_as_it_was(void);
void test_scale_applies_rounded(void);
void test_scale_apply_bounds(void);
void test_scale_saved_for_is_the_value_at_scale_one(void);
void test_scale_writing_back_what_was_read_changes_nothing(void);
void test_scale_saved_for_gives_back_the_value_set(void);
void test_scale_apply_holds_a_bad_permille_to_the_range(void);
void test_scale_with_offset_and_floor(void);
void test_judge_accepts_a_clear_result(void);
void test_judge_first_calibration_is_one(void);
void test_judge_rejects_clipping(void);
void test_judge_rejects_a_small_squeeze(void);
void test_judge_rejects_noise(void);
void test_judge_rejects_uneven_squeezes(void);
void test_judge_rejects_a_scale_out_of_range(void);
void test_judge_gives_the_first_reason(void);
void test_scale_rest_lasts_twenty_seconds(void);
void test_scale_rest_fits_the_buffer_at_any_rate(void);
void test_scale_goes_from_the_squeezes_straight_to_the_result(void);
void test_scale_refuses_the_motor_answer(void);
void test_scale_result_near_the_top_is_not_used(void);
void test_scale_uneven_squeezes_are_not_used(void);
void test_scale_fail_stops_measuring(void);
void test_scale_prompts_clench_then_relax(void);
void test_scale_single_clenches_count(void);
void test_scale_train_is_not_counted(void);
void test_scale_train_then_single_clenches_is_asked_again(void);
void test_scale_a_clench_followed_too_soon_does_not_count(void);
void test_scale_three_trains_fail(void);
void test_plain_mode_counts_quick_squeezes_as_before(void);
void test_plain_mode_is_unchanged_by_the_new_fields(void);
void test_row_has_as_many_columns_as_the_header(void);
void test_serial_line_is_the_readings_columns(void);
void test_event_names(void);
void test_carried_markers_leave_out_sensor_fault(void);
void test_recording_csv_pulse_event(void);
void test_user_mark_bits(void);
void test_user_mark_names(void);
void test_marks_follow_events_in_one_row(void);
void test_elapsed_of_a_step_older_than_the_start_is_zero(void);
void test_elapsed_counts_from_the_start(void);
void test_elapsed_across_the_millis_wrap(void);

// test_auto_record.c
void test_ar_session_start_starts_a_recording(void);
void test_ar_boot_in_automatic_is_not_a_session_start(void);
void test_ar_setting_off_starts_nothing(void);
void test_ar_plugin_control_alone_starts_nothing(void);
void test_ar_return_to_manual_keeps_recording_for_the_post_roll(void);
void test_ar_post_roll_ends_one_step_late_not_early(void);
void test_ar_automatic_again_in_the_post_roll_continues_the_same_recording(void);
void test_ar_session_moving_to_plugin_control_keeps_its_recording(void);
void test_ar_plugin_control_in_the_post_roll_neither_ends_nor_extends_it(void);
void test_ar_automatic_from_plugin_in_the_post_roll_continues_the_recording(void);
void test_ar_stop_by_hand_in_the_session_wins(void);
void test_ar_stop_by_hand_in_the_post_roll_wins(void);
void test_ar_recording_by_hand_is_left_alone(void);
void test_ar_restart_by_hand_makes_it_a_recording_by_hand(void);
void test_ar_failed_start_is_tried_once_per_session(void);
void test_ar_recording_lost_to_an_error_is_not_finished_later(void);
void test_ar_a_recording_a_client_asked_for_is_not_finished(void);
void test_ar_close_that_was_not_reported_cannot_finish_a_later_recording(void);
void test_ar_setting_turned_off_in_the_session_still_gives_the_post_roll(void);
void test_ar_clock_wrap_in_the_post_roll(void);
void test_ar_post_roll_is_three_minutes(void);

// test_calibrate.c
void test_cal_rest_gives_median_and_spread(void);
void test_cal_rest_lasts_eight_seconds(void);
void test_cal_rest_ignores_a_stray_reading(void);
void test_cal_quiet_sensor_uses_the_smallest_rise(void);
void test_cal_no_readings_fails(void);
void test_cal_readings_faster_than_the_buffer_spacing(void);
void test_cal_three_squeezes_give_the_median_height(void);
void test_cal_small_ripple_is_not_a_squeeze(void);
void test_cal_one_reading_spike_is_not_a_squeeze(void);
void test_cal_no_squeeze_times_out(void);
void test_cal_each_squeeze_has_its_own_time(void);
void test_cal_squeeze_held_too_long_fails(void);
void test_cal_times_out_without_readings(void);
void test_cal_motor_is_never_wanted_without_the_answer(void);
void test_cal_motor_answer_is_refused_outside_its_screen(void);
void test_cal_motor_answer_is_refused_just_after_the_screen_appears(void);
void test_cal_motor_runs_three_seconds_and_gives_its_noise(void);
void test_cal_motor_ends_by_time_without_readings(void);
void test_cal_motor_run_up_is_left_out_of_the_noise(void);
void test_cal_motor_stop_goes_to_the_result_without_motor_noise(void);
void test_cal_every_way_out_of_the_motor_check_stops_the_motor(void);
void test_cal_motor_is_wanted_in_no_other_phase(void);
void test_cal_suggested_limit_is_the_squeeze_times_the_percentage(void);
void test_cal_suggested_limit_stays_in_the_menu_range(void);
void test_cal_noise_is_the_larger_of_rest_and_motor(void);
void test_cal_warns_when_three_squeezes_do_not_fit_under_the_ceiling(void);
void test_cal_warns_when_noise_is_over_half_the_gate(void);
void test_cal_warns_when_the_squeezes_do_not_count(void);
void test_cal_apply_is_refused_just_after_the_result_appears(void);
void test_cal_client_run_ends_without_the_motor_check(void);
void test_cal_client_gets_only_the_suggestion_it_showed(void);
void test_cal_begin_needs_the_first_screen_and_a_buffer(void);
void test_cal_remaining_time(void);
void test_cal_clock_wrap(void);

// test_ble_links.c
void test_bl_normal_connection_counts_until_released(void);
void test_bl_failed_attempts_leave_nothing(void);
void test_bl_given_up_then_late_error_frees_the_peer(void);
void test_bl_given_up_then_late_link_is_counted_until_released(void);
void test_bl_given_up_without_any_result_is_freed_at_stop(void);
void test_bl_result_just_before_giving_up_wins(void);
void test_bl_late_result_while_another_attempt_is_awaited(void);
void test_bl_stop_with_a_queued_release_and_a_link_without_disconnect(void);
void test_bl_late_release_does_not_uncount_a_new_link(void);
void test_bl_repeated_or_unknown_disconnect_is_not_counted(void);
void test_bl_link_without_a_peer_just_ends(void);
void test_bl_only_the_latest_abandoned_peer_is_tracked(void);
void test_bl_table_holds_the_stack_maximum(void);
// test_ble_bond_record.c
void test_ble_bond_record_other_idf_size_is_stale(void);
void test_ble_bond_record_own_size_is_kept(void);
void test_ble_bond_record_unknown_key_is_kept(void);

// test_arousal_limit.c
void test_arousal_limit_off_is_unchanged(void);
void test_arousal_limit_floor_value(void);
void test_arousal_limit_floor_holds_offset(void);
void test_arousal_limit_floor_properties(void);
void test_arousal_limit_gate_base_value(void);
void test_arousal_limit_gate_base_properties(void);

// test_toast_state.c
void test_toast_same_task_replaces_its_toast(void);
void test_toast_other_task_does_not_overwrite_a_refusal(void);
void test_toast_ui_does_not_overwrite_a_plugin_message(void);
void test_toast_waiting_toasts_show_in_order_of_arrival(void);
void test_toast_task_replaces_its_waiting_toast_in_place(void);
void test_toast_blocking_goes_ahead_of_a_dismissable_toast_which_returns(void);
void test_toast_blocking_does_not_displace_another_blocking_toast(void);
void test_toast_clear_only_removes_the_callers_toast(void);
void test_toast_clear_does_not_run_the_close_handler(void);
void test_toast_append_and_progress_reach_the_callers_toast_only(void);
void test_toast_append_without_a_toast_starts_one(void);
void test_toast_text_is_cut_at_the_limit(void);
void test_toast_multiline_waits_and_returns_like_any_other(void);
void test_toast_line_is_bounded_and_the_shown_toast_survives_overflow(void);
void test_toast_empty_waiting_toast_does_not_hold_up_the_line(void);
void test_toast_dismiss_hands_back_the_close_handler_once(void);
void test_toast_wrap_long_word_stays_within_the_line_buffer(void);
void test_toast_wrap_never_exceeds_the_line_and_loses_no_text(void);
void test_toast_wrap_matches_the_old_layout_where_that_was_sound(void);

// test_config_rename.c
void test_rename_every_old_key_keeps_its_value_and_type(void);
void test_rename_false_and_out_of_range_values_are_carried_as_they_are(void);
void test_rename_new_key_wins_when_both_are_present(void);
void test_rename_current_file_is_left_alone(void);
void test_rename_ignores_anything_but_an_object(void);
void test_migrate_6_moves_the_former_feed_addresses(void);
void test_migrate_6_leaves_other_values_alone(void);
void test_migrate_chain_to_6(void);
void test_migrate_4_carries_the_edge_timing_over(void);
void test_migrate_4_never_replaces_a_new_setting(void);
void test_migrate_4_adds_nothing_that_is_not_there(void);

// test_ws_backpressure.c
void test_ws_readings_sent_when_heap_and_socket_allow(void);
void test_ws_readings_dropped_below_the_heap_floor(void);
void test_ws_readings_dropped_while_the_socket_is_backed_up(void);
void test_ws_heap_floor_sits_between_backlog_and_normal_use(void);
void test_ws_stall_starts_on_the_first_miss_and_expires_at_the_timeout(void);
void test_ws_stall_clock_restarts_after_a_frame_goes_out(void);
// end of test_ws_backpressure.c

// test_record_request.c
void test_rr_nothing_waits_at_first(void);
void test_rr_request_is_done_only_when_reported(void);
void test_rr_last_word_counts(void);
void test_rr_request_posted_while_one_runs_waits_for_its_own_report(void);
void test_rr_numbers_wrap_and_skip_zero(void);
void test_rr_withdrawn_request_never_runs(void);
void test_rr_taken_request_cannot_be_withdrawn(void);
void test_rr_withdraw_leaves_a_later_request_alone(void);
// end of test_record_request.c

// test_sample_ring.c
void test_ring_capacity_must_be_a_power_of_two(void);
void test_ring_keeps_order_and_drops_only_when_full(void);
void test_ring_indices_wrap(void);
void test_ring_write_csv_matches_direct_rows(void);
void test_ring_write_csv_after_an_error_takes_rows_but_writes_none(void);
void test_ring_two_threads_lose_nothing_uncounted(void);
// end of test_sample_ring.c

// test_recording_settings.c
void test_settings_list_is_on_the_first_rows(void);
void test_settings_list_has_no_text_and_no_key_twice(void);
void test_settings_negative_and_largest_values(void);
void test_settings_change_is_on_its_own_row(void);
void test_settings_list_keeps_the_values_of_the_start(void);
void test_settings_newest_value_gets_in_after_a_full_ring(void);
void test_settings_many_changes_at_once_take_several_rows(void);
void test_settings_fit_behind_what_the_row_says_already(void);
void test_settings_plugins_come_after_the_list(void);
void test_settings_of_a_dropped_row_go_to_the_next(void);
void test_settings_of_a_very_short_recording(void);
void test_settings_two_threads(void);
// end of test_recording_settings.c

// test_plugin_files.c
void test_plugin_file_swap_ext(void);
void test_plugin_file_candidates(void);
void test_plugin_file_prev_never_brings_back_a_removed_plugin(void);
void test_plugin_file_remove_action(void);
void test_plugin_guard_action(void);
void test_plugin_guard_next_count(void);

// test_wall_clock.c
void test_wall_clock_tz_valid(void);
void test_wall_clock_iso_local(void);
void test_restart_policy_check(void);
void test_restart_policy_recheck(void);
void test_wall_clock_name_state(void);
// test_config_recovery.c
void test_config_recovery_loads_the_backup_when_the_file_is_unusable(void);
void test_config_recovery_without_a_backup_changes_nothing(void);
void test_config_recovery_path(void);
void test_config_recovery_size_check(void);
void test_config_recovery_new_file_only_on_a_card_without_any(void);
void test_card_watch_only_a_card_that_does_not_answer_is_gone(void);
void test_card_watch_says_a_change_once(void);
void test_reset_reason_name(void);
void test_control_gap(void);
void test_cpu_use(void);
void test_motor_watchdog_trips(void);
void test_plugin_delay(void);
void test_plugin_errors(void);
void test_plugin_toast(void);
void test_motor_scale(void);
void test_accessory_halt(void);
void test_motor_holders(void);
void test_i18n_changing_the_language(void);
void test_i18n_a_file_that_cannot_be_used_leaves_english(void);
void test_i18n_format_fits(void);
void test_i18n_a_text_with_another_format_stays_english(void);
void test_motor_watchdog_leaves_alone(void);
void test_motor_watchdog_clock_wrap(void);
void test_wall_clock_epoch_valid(void);
void test_wall_clock_recording_name(void);
void test_clock_screenshot_name(void);

// test_detection.c
void test_detection_episode_off_loses_contractions_under_threshold(void);
void test_detection_episode_on_detects_them(void);
void test_detection_episode_counts_the_peak_that_starts_sustained(void);
void test_detection_episode_still_ends_without_contractions(void);
void test_detection_episode_fallback_needs_a_held_clench(void);
void test_detection_episode_hold_reports_as_before(void);
void test_detection_episode_switched_on_mid_clench_reports_no_orgasm(void);
void test_detection_episode_switched_off_mid_episode_reports_no_orgasm(void);
void test_detection_counts_are_exact_at_scale_one(void);
void test_detection_counts_scale_rounded_and_held(void);
void test_detection_threshold_follows_the_scale(void);
void test_detection_series_reports_a_contraction_series_once(void);
void test_detection_series_three_contractions_are_not_enough(void);
void test_detection_series_ignores_a_hold(void);
void test_detection_series_ignores_single_clenches(void);
void test_detection_series_reports_a_deliberate_train(void);
void test_detection_series_gate_counts_plugin_control(void);
void test_detection_gates_follow_the_gate_base(void);
void test_detection_series_counts_contractions_on_a_held_clench(void);
void test_detection_series_needs_relaxing_between_contractions(void);
void test_detection_series_gap_inside_a_pulse(void);
void test_detection_series_off_in_other_modes(void);
void test_detection_series_switch_mid_series_starts_over(void);
void test_detection_series_min_rise_and_scale(void);

// test_relax_gate.c
void test_relax_gate_off_never_skips(void);
void test_relax_gate_counts_only_after_relaxing(void);
// test_ws_peer.c
void test_ws_peer_ipv4_mapped_is_shown_as_ipv4(void);
void test_ws_peer_other_ipv6_is_left_to_inet_ntop(void);
void test_ws_peer_too_small_a_buffer_is_refused(void);
void test_ws_peer_self(void);
void test_stop_grab_button_after_stop_is_ignored(void);
void test_stop_grab_button_before_stop_is_ignored(void);
void test_stop_grab_next_push_counts(void);
void test_stop_grab_without_stop_ignores_nothing(void);

// test_motor_output.c
void test_motor_output_passes_speeds(void);
void test_motor_output_stop_has_the_last_word(void);
void test_motor_output_off_during_an_update(void);
void test_motor_output_no_memory_no_pulses(void);
void test_motor_output_control_step_makes_late_edges(void);
void test_motor_output_stop_ends_the_pulses(void);
void test_motor_output_late_callback_after_a_stop(void);
void test_motor_output_pulses_switch_the_speed_set(void);

// test_motor_pulse.c
void test_motor_pulse_limits(void);
void test_motor_pulse_without_pulses_is_the_motor(void);
void test_motor_pulse_every_rhythm_on_time(void);
void test_motor_pulse_a_little_late(void);
void test_motor_pulse_after_a_hold_up(void);
void test_motor_pulse_changes_count_from_the_next_beat(void);
void test_motor_pulse_motor_off_and_on(void);
void test_motor_pulse_motor_off_and_on_at_random(void);
void test_motor_pulse_set_and_ended_while_it_runs(void);
void test_motor_pulse_average_for_toys(void);

// test_motor_control.c
void test_motor_control_who_may_pulse(void);
void test_motor_control_every_stop_ends_pulses(void);
void test_motor_control_manual_mode_keeps_a_steady_speed(void);
void test_motor_control_another_plugin_takes_a_pulsed_motor(void);
void test_motor_control_a_pulsing_plugin_that_fails(void);
void test_motor_control_a_plugin_ends_its_pulses(void);
void test_motor_control_toys_get_the_average(void);
void test_motor_control_a_plugins_stop_in_a_control_step_counts(void);
void test_motor_control_a_pulsed_motor_taken_in_a_control_step_is_off(void);
void test_press_screen_same_screen_counts(void);
void test_press_screen_any_change_is_seen(void);
void test_press_screen_buttons_are_apart(void);
void test_press_screen_unseen_start_counts(void);
void test_save_report_good_save_shows_nothing(void);
void test_save_report_every_broken_promise_is_shown(void);
void test_save_report_knob_saves_show_the_first_failure_only(void);
void test_button_combo_alone_is_a_hold(void);
void test_button_combo_stays_after_the_other_is_let_go(void);
void test_button_combo_next_push_is_new(void);
void test_utf8_can_show_western_letters_only(void);
void test_utf8_offset_keeps_letters_whole(void);
void test_wake_press_click_on_a_dark_screen_is_swallowed_whole(void);
void test_wake_press_second_click_counts(void);
void test_wake_press_hold_from_dark_opens_nothing(void);
void test_wake_press_without_down_is_swallowed_alone(void);
void test_wake_press_on_an_active_screen_passes(void);
void test_wake_press_stop_is_never_swallowed(void);
void test_wake_press_buttons_caught_with_it_are_swallowed(void);
void test_wake_press_caught_also_after_its_hold(void);
void test_wake_press_other_button_after_a_short_tap_counts(void);
void test_wake_press_stop_caught_with_it_still_stops(void);
void test_wake_press_lost_end_is_forgotten_once_up(void);
void test_wake_press_tick_is_right_across_the_clock_wrap(void);
void test_plugin_config_int_range(void);
void test_plugin_config_whole(void);
void test_plugin_config_lock(void);
void test_plugin_config_off_stops_motor(void);
void test_control_lock_owner_turned_off_unlocks(void);
void test_control_lock_other_plugin_turned_off_keeps_lock(void);
void test_control_lock_without_owner_never_released_by_owner(void);
void test_control_lock_escape_clears_owner(void);
void test_control_lock_long_names_compare_cut(void);
void test_control_lock_reason_is_never_cut_inside_a_character(void);
void test_control_lock_owner_cut_inside_a_character_still_matches(void);
void test_control_lock_seq_moves_on_each_change(void);
void test_control_lock_held_by(void);
void test_control_lock_snapshot_is_a_copy(void);
void test_control_lock_publish_last_report_is_the_state(void);
void test_control_lock_publish_once_when_unchanged(void);
void test_plugin_live_heap_floor(void);
void test_plugin_live_codes(void);
void test_plugin_live_box_normal_round(void);
void test_plugin_live_box_withdrawn_before_taken(void);
void test_plugin_live_box_abandoned_while_running(void);
void test_plugin_live_box_abandon_after_finish_or_before_take(void);
void test_oled_level_lit_restores_u8g2_init_values(void);
void test_oled_level_dim_lowers_contrast_precharge_and_vcomh(void);
void test_inflation_percent_rounds_and_bounds(void);
void test_inflation_status_boundaries(void);
void test_inflation_tracker_settles_then_holds_while_motor_runs(void);
void test_inflation_tracker_smooths_a_short_clench(void);
void test_plugin_parts_members_and_split_sections(void);
void test_plugin_parts_strings_and_brackets(void);
void test_plugin_parts_not_walked(void);
void test_plugin_parts_duplicate_sections(void);
void test_knob_light_set_stores_and_forwards(void);
void test_knob_light_report_rate(void);
void test_knob_light_show_runs_through(void);
void test_knob_light_show_yields(void);
void test_knob_light_no_direct_hal_calls(void);
// test_name_cut.c
void test_name_cut_short_names_are_copied_whole(void);
void test_name_cut_long_names_end_at_the_limit(void);
void test_name_cut_never_splits_a_character(void);
void test_name_cut_small_buffers(void);
// test_ramp_stop.c
void test_ramp_stop_ramps_from_min_to_max(void);
void test_ramp_stop_ramp_time_0_is_full_speed_at_once(void);
void test_ramp_stop_min_above_max_holds_max(void);
// test_motor_speed_range.c
void test_motor_speed_range_min_above_max_is_lowered_to_max(void);
void test_motor_speed_range_min_equal_to_max_is_kept(void);
void test_motor_speed_range_normal_values_are_unchanged(void);
// test_tscode_speed.c
void test_tscode_speed_percentage_in_range(void);
void test_tscode_speed_percentage_out_of_range(void);
void test_tscode_speed_plain_values(void);

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_add);
    // test_web_ui_http.c
    RUN_TEST(test_web_ui_gzip_crc_is_read_from_the_trailer);
    RUN_TEST(test_web_ui_gzip_crc_refuses_what_is_not_gzip);
    RUN_TEST(test_web_ui_etag_format);
    RUN_TEST(test_web_ui_etag_is_always_a_valid_header);
    RUN_TEST(test_web_ui_etag_needs_room);
    RUN_TEST(test_web_ui_if_none_match_single_and_weak);
    RUN_TEST(test_web_ui_if_none_match_lists_and_star);
    RUN_TEST(test_web_ui_if_none_match_odd_input);
    RUN_TEST(test_web_ui_route_plain_get_gets_the_page);
    RUN_TEST(test_web_ui_route_handshake_and_frames_do_not);
    RUN_TEST(test_web_ui_head_for_the_page);
    RUN_TEST(test_web_ui_head_not_modified_has_no_body_headers);
    RUN_TEST(test_web_ui_head_needs_room);
    RUN_TEST(test_web_ui_send_all_sends_everything_in_slices);
    RUN_TEST(test_web_ui_send_all_stalled_peer_ends_at_the_deadline);
    RUN_TEST(test_web_ui_send_all_slow_peer_ends_at_the_deadline);
    RUN_TEST(test_web_ui_send_all_never_writes_after_the_deadline);
    RUN_TEST(test_web_ui_send_all_errors);
    RUN_TEST(test_web_ui_send_all_a_write_taking_nothing_fails);
    RUN_TEST(test_web_ui_send_all_alone_takes_the_longer_time);
    RUN_TEST(test_web_ui_send_all_alone_ends_at_the_longer_deadline);
    RUN_TEST(test_web_ui_send_all_somebody_before_the_deadline_waits_as_before);
    RUN_TEST(test_web_ui_send_all_somebody_after_the_deadline_ends_the_load_at_once);
    RUN_TEST(test_web_ui_send_all_no_write_once_somebody_has_come);
    RUN_TEST(test_web_ui_send_all_not_alone_once_is_for_the_rest_of_the_load);
    RUN_TEST(test_web_ui_send_all_the_longer_time_changes_nothing_on_a_good_link);
    // end of test_web_ui_http.c
    // test_console_policy.c
    RUN_TEST(test_console_policy_allows_the_read_only_commands);
    RUN_TEST(test_console_policy_refuses_every_other_command);
    RUN_TEST(test_console_policy_refuses_wrong_arguments);
    RUN_TEST(test_console_policy_refuses_output_to_a_file);
    RUN_TEST(test_console_policy_keeps_paths_on_the_card);
    RUN_TEST(test_console_policy_empty_and_odd_input);
    RUN_TEST(test_console_policy_list_matches_the_table);
    RUN_TEST(test_console_policy_names_the_file_of_cat);
    RUN_TEST(test_console_policy_refuses_the_history_file);
    RUN_TEST(test_console_history_skips_the_wifi_key);
    RUN_TEST(test_console_printable_keeps_text_and_line_ends);
    RUN_TEST(test_console_private_key_text_is_recognised);
    RUN_TEST(test_console_sanitize_keeps_good_utf8);
    RUN_TEST(test_console_sanitize_replaces_what_is_not_utf8);
    // end of test_console_policy.c
    // test_firmware_image.c
    RUN_TEST(test_firmware_image_takes_our_builds);
    RUN_TEST(test_firmware_image_refuses_other_files);
    RUN_TEST(test_firmware_image_refuses_other_projects);
    RUN_TEST(test_firmware_image_size_must_be_exact);
    RUN_TEST(test_firmware_image_partition_limit);
    RUN_TEST(test_firmware_image_follows_the_file);
    RUN_TEST(test_firmware_check_codes);
    // end of test_firmware_image.c
    // test_firmware_update.c
    RUN_TEST(test_firmware_update_upload);
    RUN_TEST(test_firmware_update_erase_steps_of_the_real_flash);
    RUN_TEST(test_firmware_update_connection_lost_at_every_piece);
    RUN_TEST(test_firmware_update_power_cut_at_every_step);
    RUN_TEST(test_firmware_update_flash_errors);
    RUN_TEST(test_firmware_update_damaged_on_the_way);
    RUN_TEST(test_firmware_update_order_and_repeats);
    RUN_TEST(test_firmware_update_two_clients);
    RUN_TEST(test_firmware_update_refusals);
    RUN_TEST(test_firmware_update_things_that_happen_while_it_prepares);
    RUN_TEST(test_firmware_update_online);
    RUN_TEST(test_firmware_update_from_another_page);
    // end of test_firmware_update.c
    // test_update_address.c
    RUN_TEST(test_update_address_config_set_from_another_page);
    RUN_TEST(test_update_address_config_set_from_the_own_page);
    RUN_TEST(test_update_address_has_no_old_name);
    RUN_TEST(test_update_address_plugins_never);
    // test_web_origin.c
    RUN_TEST(test_web_origin_host_of_the_request);
    RUN_TEST(test_web_origin_ports);
    RUN_TEST(test_web_origin_behind_a_proxy);
    RUN_TEST(test_web_origin_ipv6);
    RUN_TEST(test_web_origin_own_address_whatever_host_says);
    RUN_TEST(test_web_origin_malformed);
    RUN_TEST(test_web_origin_no_header);
    // end of test_web_origin.c
    // test_transfer.c
    RUN_TEST(test_deflate_unpacks_to_what_was_packed);
    RUN_TEST(test_deflate_packs_a_recording_to_less_than_half);
    RUN_TEST(test_deflate_says_when_it_does_not_fit_and_writes_nothing_past_the_room);
    RUN_TEST(test_log_reader_reads_a_file_in_order_and_closes_it_at_its_end);
    RUN_TEST(test_log_reader_gives_what_is_asked_for_whatever_came_before);
    RUN_TEST(test_log_reader_errors_leave_nothing_open);
    RUN_TEST(test_log_reader_is_idle_two_seconds_after_the_last_piece);
    RUN_TEST(test_transfer_plugin_names);
    RUN_TEST(test_transfer_log_names);
    RUN_TEST(test_transfer_crc32_is_the_zlib_one);
    RUN_TEST(test_base64_known_values);
    RUN_TEST(test_base64_every_byte_value_and_length);
    RUN_TEST(test_base64_refuses_what_is_not_base64);
    RUN_TEST(test_transfer_upload_in_any_piece_size);
    RUN_TEST(test_transfer_upload_checks_at_the_end);
    RUN_TEST(test_transfer_upload_refuses_bad_content_at_once);
    RUN_TEST(test_transfer_upload_refuses_members_twice);
    RUN_TEST(test_transfer_upload_permissions);
    RUN_TEST(test_transfer_upload_order_and_sizes);
    RUN_TEST(test_transfer_limits_fit_the_frame);
    // end of test_transfer.c
    // test_pressure_fault.c
    RUN_TEST(test_pressure_fault_values);
    RUN_TEST(test_pressure_fault_single_fault_is_skipped_only);
    RUN_TEST(test_pressure_fault_trips_after_300_ms_at_the_usual_rate);
    RUN_TEST(test_pressure_fault_trip_time_does_not_depend_on_the_rate);
    RUN_TEST(test_pressure_fault_a_long_step_alone_does_not_trip);
    RUN_TEST(test_pressure_fault_good_reading_restarts_the_count);
    RUN_TEST(test_pressure_fault_recovers_after_a_second_of_good_readings);
    RUN_TEST(test_pressure_fault_survives_the_clock_wrapping);
    // end of test_pressure_fault.c
    // test_stop_latch.c
    RUN_TEST(test_stop_latch_starts_clear_and_allows_plugins);
    RUN_TEST(test_stop_latch_refuses_plugins_and_logs_once_per_stop);
    RUN_TEST(test_stop_latch_repeated_stops_stay_latched);
    RUN_TEST(test_stop_latch_device_input_clears_it);
    RUN_TEST(test_stop_latch_knob_without_a_turn_does_not_clear_it);
    RUN_TEST(test_stop_latch_locked_buttons_do_not_clear_it);
    RUN_TEST(test_stop_latch_stop_button_never_clears_it);
    RUN_TEST(test_stop_latch_set_mode_clears_only_for_automatic_or_plugin);
    RUN_TEST(test_stop_latch_set_motor_clears_only_above_zero);
    RUN_TEST(test_stop_latch_settings_and_stop_never_clear_it);
    RUN_TEST(test_stop_latch_input_while_clear_changes_nothing);
    RUN_TEST(test_stop_latch_clears_then_latches_again);
    RUN_TEST(test_stop_latch_input_names);
    // end of test_stop_latch.c
    // test_control_report.c
    RUN_TEST(test_report_denial_reason_names);
    RUN_TEST(test_report_control_state_names);
    RUN_TEST(test_report_cooldown_left_counts_down);
    RUN_TEST(test_report_cooldown_left_without_any_cooldown);
    RUN_TEST(test_report_cooldown_started_just_after_the_sample_time);
    RUN_TEST(test_report_cooldown_left_across_the_clock_wrap);
    RUN_TEST(test_report_cooldown_left_of_a_very_long_cooldown);
    // end of test_control_report.c
    // test_config_schema.c
    RUN_TEST(test_schema_lists_every_setting_once);
    RUN_TEST(test_schema_types_and_defaults_come_from_the_list);
    RUN_TEST(test_schema_opt_in_calibration_settings_default_off);
    RUN_TEST(test_schema_storage_matches_the_config_struct);
    RUN_TEST(test_schema_takes_only_values_that_fit_the_setting);
    RUN_TEST(test_schema_members_that_are_no_settings);
    RUN_TEST(test_schema_units_come_from_the_key);
    RUN_TEST(test_schema_only_the_wifi_password_is_secret);
    RUN_TEST(test_schema_every_help_text_belongs_to_a_setting);
    RUN_TEST(test_schema_no_help_text_is_left_out);
    RUN_TEST(test_schema_json_for_each_type);
    RUN_TEST(test_schema_only_the_remote_console_switch_is_local_only);
    RUN_TEST(test_schema_hides_only_the_two_console_settings);
    RUN_TEST(test_pattern_waves_between_min_and_max);
    RUN_TEST(test_pattern_stops_at_the_limit_and_starts_over);
    RUN_TEST(test_pattern_keeps_min_and_max_in_order);
    // test_waveform_modes.c
    RUN_TEST(test_waveform_speeds_stay_between_min_and_max);
    RUN_TEST(test_waveform_min_above_max_holds_max);
    RUN_TEST(test_waveform_ramp_time_0_is_full_height_at_once);
    RUN_TEST(test_waveform_odd_ticks_give_finite_speeds);
    RUN_TEST(test_waveform_staircase_goes_four_up_one_back);
    RUN_TEST(test_waveform_heartbeat_pulses_at_the_top_of_the_ramp);
    RUN_TEST(test_waveform_heartbeat_is_slow_at_the_bottom_of_the_ramp);
    RUN_TEST(test_waveform_surge_gaps_and_bursts_within_their_ranges);
    RUN_TEST(test_waveform_150_s_means_match_the_research);
    RUN_TEST(test_waveform_controllers_start_again_from_scratch);
    RUN_TEST(test_waveform_controllers_switched_while_running_stay_in_range);
    RUN_TEST(test_sd_jobs_run_in_order);
    RUN_TEST(test_sd_jobs_latest_content_wins_while_waiting);
    RUN_TEST(test_sd_jobs_a_file_being_written_is_not_replaced);
    RUN_TEST(test_sd_jobs_full_queue_refuses_new_files_only);
    RUN_TEST(test_file_replace_writes_and_replaces);
    RUN_TEST(test_file_replace_cut_states_read_old_or_new);
    RUN_TEST(test_file_replace_refuses_bad_arguments);
    RUN_TEST(test_bmp_mono_header);
    RUN_TEST(test_bmp_mono_pixels_land_upright);
    RUN_TEST(test_schema_remote_console_is_off_unless_set);
    RUN_TEST(test_schema_json_never_shows_a_value_for_the_password);
    RUN_TEST(test_schema_json_names_enum_values_only_when_they_fit_the_range);
    RUN_TEST(test_schema_json_help_is_included_and_escaped);
    RUN_TEST(test_schema_json_reports_a_buffer_that_is_too_small);
    RUN_TEST(test_schema_every_setting_fits_one_page_with_its_help);
    RUN_TEST(test_schema_writes_the_values_of_the_settings);
    RUN_TEST(test_schema_restart_flag_only_on_settings_read_at_start_up);
    RUN_TEST(test_restart_changes_list_only_changed_restart_settings);
    RUN_TEST(test_restart_fingerprint_reads_the_value_not_the_storage);
    // end of test_config_schema.c
    // test_config_rename.c
    RUN_TEST(test_rename_every_old_key_keeps_its_value_and_type);
    RUN_TEST(test_rename_false_and_out_of_range_values_are_carried_as_they_are);
    RUN_TEST(test_rename_new_key_wins_when_both_are_present);
    RUN_TEST(test_rename_current_file_is_left_alone);
    RUN_TEST(test_rename_ignores_anything_but_an_object);
    RUN_TEST(test_migrate_6_moves_the_former_feed_addresses);
    RUN_TEST(test_migrate_6_leaves_other_values_alone);
    RUN_TEST(test_migrate_chain_to_6);
    RUN_TEST(test_migrate_4_carries_the_edge_timing_over);
    RUN_TEST(test_migrate_4_never_replaces_a_new_setting);
    RUN_TEST(test_migrate_4_adds_nothing_that_is_not_there);
    // end of test_config_rename.c
    // test_redact.c
    RUN_TEST(test_redact_config_get_prints_stars);
    RUN_TEST(test_redact_every_occurrence);
    RUN_TEST(test_redact_short_password_gets_as_many_stars_as_it_had);
    RUN_TEST(test_redact_without_a_password_changes_nothing);
    RUN_TEST(test_redact_config_list_hides_the_member_whatever_it_holds);
    RUN_TEST(test_redact_member_with_escaped_quotes);
    RUN_TEST(test_redact_member_cut_off_by_the_size_limit);
    RUN_TEST(test_redact_other_members_are_left_alone);
    RUN_TEST(test_redact_password_cut_off_by_the_size_limit);
    RUN_TEST(test_redact_mentions_secret_in_any_form);
    // end of test_redact.c
    // test_file_search.c
    RUN_TEST(test_file_contains);
    // test_json_scan.c
    RUN_TEST(test_json_depth_of_ordinary_commands);
    RUN_TEST(test_json_depth_ignores_brackets_inside_strings);
    RUN_TEST(test_json_depth_of_a_frame_full_of_brackets);
    RUN_TEST(test_json_depth_counts_the_deepest_point_not_the_total);
    RUN_TEST(test_json_check_accepts_well_formed_json);
    RUN_TEST(test_json_scan_member_finds_a_top_level_stop);
    RUN_TEST(test_json_scan_member_is_not_fooled);
    RUN_TEST(test_json_check_refuses_broken_json);
    RUN_TEST(test_json_check_numbers_follow_the_grammar);
    RUN_TEST(test_json_check_numbers_no_longer_than_the_parser_reads);
    RUN_TEST(test_json_check_surrogate_pairs_must_be_whole);
    RUN_TEST(test_json_check_copies_top_level_strings);
    RUN_TEST(test_json_check_copies_only_plain_top_level_string_values);
    RUN_TEST(test_json_check_capture_survives_broken_input);
    RUN_TEST(test_json_check_can_require_an_object);
    RUN_TEST(test_json_check_stops_at_its_depth_limit);
    RUN_TEST(test_json_check_tracks_objects_and_arrays_at_every_depth);
    RUN_TEST(test_json_check_stays_failed);
    RUN_TEST(test_json_values_of_ordinary_commands);
    RUN_TEST(test_json_values_ignore_commas_and_brackets_inside_strings);
    RUN_TEST(test_json_values_are_an_upper_bound_for_a_full_config_set);
    RUN_TEST(test_json_values_of_a_frame_full_of_values);
    // end of test_json_scan.c
    // test_json_print.c
    RUN_TEST(test_json_print_is_what_cjson_prints);
    RUN_TEST(test_json_print_counts_exactly);
    RUN_TEST(test_json_print_longer_than_counted);
    // end of test_json_print.c
    // test_json_text.c
    RUN_TEST(test_json_text_is_what_cjson_prints);
    RUN_TEST(test_json_text_the_largest_numbers);
    RUN_TEST(test_json_text_a_value_without_its_name);
    RUN_TEST(test_json_text_leaves_room_in_front);
    RUN_TEST(test_json_text_never_writes_past_its_room);
    RUN_TEST(test_json_text_a_value_that_grows_meanwhile);
    // end of test_json_text.c
    // test_json_const.c
    RUN_TEST(test_json_const_refers_to_texts_in_flash);
    RUN_TEST(test_json_const_copies_everything_else);
    RUN_TEST(test_json_const_adds_what_cjson_adds);
    // end of test_json_const.c
    RUN_TEST(test_header_is_unchanged);
    RUN_TEST(test_row_without_events);
    RUN_TEST(test_row_calibration_marker);
    RUN_TEST(test_row_series_marker);
    RUN_TEST(test_row_user_stop_marker);
    RUN_TEST(test_row_recording_start_event);
    RUN_TEST(test_ring_write_csv_first_tags_only_the_first_row);
    RUN_TEST(test_ring_write_csv_says_the_pulses);
    RUN_TEST(test_detection_reports_its_source);
    RUN_TEST(test_detection_lowest_min_peaks_needs_a_series);
    RUN_TEST(test_detection_highest_min_peaks_still_reports);
    RUN_TEST(test_detection_boost_ends_with_a_lasting_rise_in_every_mode);
    RUN_TEST(test_detection_boost_ends_also_during_a_rhythm);
    RUN_TEST(test_detection_boost_is_back_for_the_next_clench);
    RUN_TEST(test_detection_boost_in_auto_is_the_state);
    RUN_TEST(test_scale_is_one_without_a_calibration);
    RUN_TEST(test_scale_is_clench_over_reference_rounded);
    RUN_TEST(test_scale_is_held_to_half_and_double);
    RUN_TEST(test_scale_one_leaves_every_value_exactly_as_it_was);
    RUN_TEST(test_scale_applies_rounded);
    RUN_TEST(test_scale_apply_bounds);
    RUN_TEST(test_scale_saved_for_is_the_value_at_scale_one);
    RUN_TEST(test_scale_writing_back_what_was_read_changes_nothing);
    RUN_TEST(test_scale_saved_for_gives_back_the_value_set);
    RUN_TEST(test_scale_apply_holds_a_bad_permille_to_the_range);
    RUN_TEST(test_scale_with_offset_and_floor);
    RUN_TEST(test_judge_accepts_a_clear_result);
    RUN_TEST(test_judge_first_calibration_is_one);
    RUN_TEST(test_judge_rejects_clipping);
    RUN_TEST(test_judge_rejects_a_small_squeeze);
    RUN_TEST(test_judge_rejects_noise);
    RUN_TEST(test_judge_rejects_uneven_squeezes);
    RUN_TEST(test_judge_rejects_a_scale_out_of_range);
    RUN_TEST(test_judge_gives_the_first_reason);
    RUN_TEST(test_scale_rest_lasts_twenty_seconds);
    RUN_TEST(test_scale_rest_fits_the_buffer_at_any_rate);
    RUN_TEST(test_scale_goes_from_the_squeezes_straight_to_the_result);
    RUN_TEST(test_scale_refuses_the_motor_answer);
    RUN_TEST(test_scale_result_near_the_top_is_not_used);
    RUN_TEST(test_scale_uneven_squeezes_are_not_used);
    RUN_TEST(test_scale_fail_stops_measuring);
    RUN_TEST(test_scale_prompts_clench_then_relax);
    RUN_TEST(test_scale_single_clenches_count);
    RUN_TEST(test_scale_train_is_not_counted);
    RUN_TEST(test_scale_train_then_single_clenches_is_asked_again);
    RUN_TEST(test_scale_a_clench_followed_too_soon_does_not_count);
    RUN_TEST(test_scale_three_trains_fail);
    RUN_TEST(test_plain_mode_counts_quick_squeezes_as_before);
    RUN_TEST(test_plain_mode_is_unchanged_by_the_new_fields);
    RUN_TEST(test_row_has_as_many_columns_as_the_header);
    RUN_TEST(test_serial_line_is_the_readings_columns);
    RUN_TEST(test_event_names);
    RUN_TEST(test_carried_markers_leave_out_sensor_fault);
    RUN_TEST(test_recording_csv_pulse_event);
    RUN_TEST(test_user_mark_bits);
    RUN_TEST(test_user_mark_names);
    RUN_TEST(test_marks_follow_events_in_one_row);
    RUN_TEST(test_elapsed_of_a_step_older_than_the_start_is_zero);
    RUN_TEST(test_elapsed_counts_from_the_start);
    RUN_TEST(test_elapsed_across_the_millis_wrap);
    RUN_TEST(test_ar_session_start_starts_a_recording);
    RUN_TEST(test_ar_boot_in_automatic_is_not_a_session_start);
    RUN_TEST(test_ar_setting_off_starts_nothing);
    RUN_TEST(test_ar_plugin_control_alone_starts_nothing);
    RUN_TEST(test_ar_return_to_manual_keeps_recording_for_the_post_roll);
    RUN_TEST(test_ar_post_roll_ends_one_step_late_not_early);
    RUN_TEST(test_ar_automatic_again_in_the_post_roll_continues_the_same_recording);
    RUN_TEST(test_ar_session_moving_to_plugin_control_keeps_its_recording);
    RUN_TEST(test_ar_plugin_control_in_the_post_roll_neither_ends_nor_extends_it);
    RUN_TEST(test_ar_automatic_from_plugin_in_the_post_roll_continues_the_recording);
    RUN_TEST(test_ar_stop_by_hand_in_the_session_wins);
    RUN_TEST(test_ar_stop_by_hand_in_the_post_roll_wins);
    RUN_TEST(test_ar_recording_by_hand_is_left_alone);
    RUN_TEST(test_ar_restart_by_hand_makes_it_a_recording_by_hand);
    RUN_TEST(test_ar_failed_start_is_tried_once_per_session);
    RUN_TEST(test_ar_recording_lost_to_an_error_is_not_finished_later);
    RUN_TEST(test_ar_a_recording_a_client_asked_for_is_not_finished);
    RUN_TEST(test_ar_close_that_was_not_reported_cannot_finish_a_later_recording);
    RUN_TEST(test_ar_setting_turned_off_in_the_session_still_gives_the_post_roll);
    RUN_TEST(test_ar_clock_wrap_in_the_post_roll);
    RUN_TEST(test_ar_post_roll_is_three_minutes);
    // test_record_request.c
    RUN_TEST(test_rr_nothing_waits_at_first);
    RUN_TEST(test_rr_request_is_done_only_when_reported);
    RUN_TEST(test_rr_last_word_counts);
    RUN_TEST(test_rr_request_posted_while_one_runs_waits_for_its_own_report);
    RUN_TEST(test_rr_numbers_wrap_and_skip_zero);
    RUN_TEST(test_rr_withdrawn_request_never_runs);
    RUN_TEST(test_rr_taken_request_cannot_be_withdrawn);
    RUN_TEST(test_rr_withdraw_leaves_a_later_request_alone);
    // test_sample_ring.c
    RUN_TEST(test_ring_capacity_must_be_a_power_of_two);
    RUN_TEST(test_ring_keeps_order_and_drops_only_when_full);
    RUN_TEST(test_ring_indices_wrap);
    RUN_TEST(test_ring_write_csv_matches_direct_rows);
    RUN_TEST(test_ring_write_csv_after_an_error_takes_rows_but_writes_none);
    RUN_TEST(test_ring_two_threads_lose_nothing_uncounted);

    // test_recording_settings.c
    RUN_TEST(test_settings_list_is_on_the_first_rows);
    RUN_TEST(test_settings_list_has_no_text_and_no_key_twice);
    RUN_TEST(test_settings_negative_and_largest_values);
    RUN_TEST(test_settings_change_is_on_its_own_row);
    RUN_TEST(test_settings_list_keeps_the_values_of_the_start);
    RUN_TEST(test_settings_newest_value_gets_in_after_a_full_ring);
    RUN_TEST(test_settings_many_changes_at_once_take_several_rows);
    RUN_TEST(test_settings_fit_behind_what_the_row_says_already);
    RUN_TEST(test_settings_plugins_come_after_the_list);
    RUN_TEST(test_settings_of_a_dropped_row_go_to_the_next);
    RUN_TEST(test_settings_of_a_very_short_recording);
    RUN_TEST(test_settings_two_threads);
    RUN_TEST(test_cal_rest_gives_median_and_spread);
    RUN_TEST(test_cal_rest_lasts_eight_seconds);
    RUN_TEST(test_cal_rest_ignores_a_stray_reading);
    RUN_TEST(test_cal_quiet_sensor_uses_the_smallest_rise);
    RUN_TEST(test_cal_no_readings_fails);
    RUN_TEST(test_cal_readings_faster_than_the_buffer_spacing);
    RUN_TEST(test_cal_three_squeezes_give_the_median_height);
    RUN_TEST(test_cal_small_ripple_is_not_a_squeeze);
    RUN_TEST(test_cal_one_reading_spike_is_not_a_squeeze);
    RUN_TEST(test_cal_no_squeeze_times_out);
    RUN_TEST(test_cal_each_squeeze_has_its_own_time);
    RUN_TEST(test_cal_squeeze_held_too_long_fails);
    RUN_TEST(test_cal_times_out_without_readings);
    RUN_TEST(test_cal_motor_is_never_wanted_without_the_answer);
    RUN_TEST(test_cal_motor_answer_is_refused_outside_its_screen);
    RUN_TEST(test_cal_motor_answer_is_refused_just_after_the_screen_appears);
    RUN_TEST(test_cal_motor_runs_three_seconds_and_gives_its_noise);
    RUN_TEST(test_cal_motor_ends_by_time_without_readings);
    RUN_TEST(test_cal_motor_run_up_is_left_out_of_the_noise);
    RUN_TEST(test_cal_motor_stop_goes_to_the_result_without_motor_noise);
    RUN_TEST(test_cal_every_way_out_of_the_motor_check_stops_the_motor);
    RUN_TEST(test_cal_motor_is_wanted_in_no_other_phase);
    RUN_TEST(test_cal_suggested_limit_is_the_squeeze_times_the_percentage);
    RUN_TEST(test_cal_suggested_limit_stays_in_the_menu_range);
    RUN_TEST(test_cal_noise_is_the_larger_of_rest_and_motor);
    RUN_TEST(test_cal_warns_when_three_squeezes_do_not_fit_under_the_ceiling);
    RUN_TEST(test_cal_warns_when_noise_is_over_half_the_gate);
    RUN_TEST(test_cal_warns_when_the_squeezes_do_not_count);
    RUN_TEST(test_cal_apply_is_refused_just_after_the_result_appears);
    RUN_TEST(test_cal_client_run_ends_without_the_motor_check);
    RUN_TEST(test_cal_client_gets_only_the_suggestion_it_showed);
    RUN_TEST(test_cal_begin_needs_the_first_screen_and_a_buffer);
    RUN_TEST(test_cal_remaining_time);
    RUN_TEST(test_cal_clock_wrap);
    RUN_TEST(test_bl_normal_connection_counts_until_released);
    RUN_TEST(test_bl_failed_attempts_leave_nothing);
    RUN_TEST(test_bl_given_up_then_late_error_frees_the_peer);
    RUN_TEST(test_bl_given_up_then_late_link_is_counted_until_released);
    RUN_TEST(test_bl_given_up_without_any_result_is_freed_at_stop);
    RUN_TEST(test_bl_result_just_before_giving_up_wins);
    RUN_TEST(test_bl_late_result_while_another_attempt_is_awaited);
    RUN_TEST(test_bl_stop_with_a_queued_release_and_a_link_without_disconnect);
    RUN_TEST(test_bl_late_release_does_not_uncount_a_new_link);
    RUN_TEST(test_bl_repeated_or_unknown_disconnect_is_not_counted);
    RUN_TEST(test_bl_link_without_a_peer_just_ends);
    RUN_TEST(test_bl_only_the_latest_abandoned_peer_is_tracked);
    RUN_TEST(test_bl_table_holds_the_stack_maximum);
    // test_ble_bond_record.c
    RUN_TEST(test_ble_bond_record_other_idf_size_is_stale);
    RUN_TEST(test_ble_bond_record_own_size_is_kept);
    RUN_TEST(test_ble_bond_record_unknown_key_is_kept);
    RUN_TEST(test_toast_same_task_replaces_its_toast);
    RUN_TEST(test_toast_other_task_does_not_overwrite_a_refusal);
    RUN_TEST(test_toast_ui_does_not_overwrite_a_plugin_message);
    RUN_TEST(test_toast_waiting_toasts_show_in_order_of_arrival);
    RUN_TEST(test_toast_task_replaces_its_waiting_toast_in_place);
    RUN_TEST(test_toast_blocking_goes_ahead_of_a_dismissable_toast_which_returns);
    RUN_TEST(test_toast_blocking_does_not_displace_another_blocking_toast);
    RUN_TEST(test_toast_clear_only_removes_the_callers_toast);
    RUN_TEST(test_toast_clear_does_not_run_the_close_handler);
    RUN_TEST(test_toast_append_and_progress_reach_the_callers_toast_only);
    RUN_TEST(test_toast_append_without_a_toast_starts_one);
    RUN_TEST(test_toast_text_is_cut_at_the_limit);
    RUN_TEST(test_toast_multiline_waits_and_returns_like_any_other);
    RUN_TEST(test_toast_line_is_bounded_and_the_shown_toast_survives_overflow);
    RUN_TEST(test_toast_empty_waiting_toast_does_not_hold_up_the_line);
    RUN_TEST(test_toast_dismiss_hands_back_the_close_handler_once);
    RUN_TEST(test_toast_wrap_long_word_stays_within_the_line_buffer);
    RUN_TEST(test_toast_wrap_never_exceeds_the_line_and_loses_no_text);
    RUN_TEST(test_toast_wrap_matches_the_old_layout_where_that_was_sound);
    RUN_TEST(test_arousal_limit_off_is_unchanged);
    RUN_TEST(test_arousal_limit_floor_value);
    RUN_TEST(test_arousal_limit_floor_holds_offset);
    RUN_TEST(test_arousal_limit_floor_properties);
    RUN_TEST(test_arousal_limit_gate_base_value);
    RUN_TEST(test_arousal_limit_gate_base_properties);
    RUN_TEST(test_ws_readings_sent_when_heap_and_socket_allow);
    RUN_TEST(test_ws_readings_dropped_below_the_heap_floor);
    RUN_TEST(test_ws_readings_dropped_while_the_socket_is_backed_up);
    RUN_TEST(test_ws_heap_floor_sits_between_backlog_and_normal_use);
    RUN_TEST(test_ws_stall_starts_on_the_first_miss_and_expires_at_the_timeout);
    RUN_TEST(test_ws_stall_clock_restarts_after_a_frame_goes_out);
    RUN_TEST(test_plugin_file_swap_ext);
    RUN_TEST(test_plugin_file_candidates);
    RUN_TEST(test_plugin_file_prev_never_brings_back_a_removed_plugin);
    RUN_TEST(test_plugin_file_remove_action);
    RUN_TEST(test_plugin_guard_action);
    RUN_TEST(test_plugin_guard_next_count);
    RUN_TEST(test_wall_clock_tz_valid);
    RUN_TEST(test_wall_clock_epoch_valid);
    RUN_TEST(test_wall_clock_recording_name);
    RUN_TEST(test_clock_screenshot_name);
    RUN_TEST(test_wall_clock_iso_local);
    RUN_TEST(test_restart_policy_check);
    RUN_TEST(test_restart_policy_recheck);
    RUN_TEST(test_wall_clock_name_state);
    RUN_TEST(test_config_recovery_loads_the_backup_when_the_file_is_unusable);
    RUN_TEST(test_config_recovery_without_a_backup_changes_nothing);
    RUN_TEST(test_config_recovery_path);
    RUN_TEST(test_config_recovery_size_check);
    RUN_TEST(test_config_recovery_new_file_only_on_a_card_without_any);
    RUN_TEST(test_card_watch_only_a_card_that_does_not_answer_is_gone);
    RUN_TEST(test_card_watch_says_a_change_once);
    RUN_TEST(test_reset_reason_name);
    RUN_TEST(test_control_gap);
    RUN_TEST(test_cpu_use);
    RUN_TEST(test_plugin_delay);
    RUN_TEST(test_plugin_errors);
    RUN_TEST(test_plugin_toast);
    RUN_TEST(test_motor_scale);
    RUN_TEST(test_accessory_halt);
    RUN_TEST(test_motor_holders);
    RUN_TEST(test_i18n_changing_the_language);
    RUN_TEST(test_i18n_a_file_that_cannot_be_used_leaves_english);
    RUN_TEST(test_i18n_format_fits);
    RUN_TEST(test_i18n_a_text_with_another_format_stays_english);
    RUN_TEST(test_motor_watchdog_trips);
    RUN_TEST(test_motor_watchdog_leaves_alone);
    RUN_TEST(test_motor_watchdog_clock_wrap);
    RUN_TEST(test_detection_episode_off_loses_contractions_under_threshold);
    RUN_TEST(test_detection_episode_on_detects_them);
    RUN_TEST(test_detection_episode_counts_the_peak_that_starts_sustained);
    RUN_TEST(test_detection_episode_still_ends_without_contractions);
    RUN_TEST(test_detection_episode_fallback_needs_a_held_clench);
    RUN_TEST(test_detection_episode_hold_reports_as_before);
    RUN_TEST(test_detection_episode_switched_on_mid_clench_reports_no_orgasm);
    RUN_TEST(test_detection_episode_switched_off_mid_episode_reports_no_orgasm);
    RUN_TEST(test_detection_counts_are_exact_at_scale_one);
    RUN_TEST(test_detection_counts_scale_rounded_and_held);
    RUN_TEST(test_detection_threshold_follows_the_scale);
    RUN_TEST(test_detection_series_reports_a_contraction_series_once);
    RUN_TEST(test_detection_series_three_contractions_are_not_enough);
    RUN_TEST(test_detection_series_ignores_a_hold);
    RUN_TEST(test_detection_series_ignores_single_clenches);
    RUN_TEST(test_detection_series_reports_a_deliberate_train);
    RUN_TEST(test_detection_series_gate_counts_plugin_control);
    RUN_TEST(test_detection_gates_follow_the_gate_base);
    RUN_TEST(test_detection_series_counts_contractions_on_a_held_clench);
    RUN_TEST(test_detection_series_needs_relaxing_between_contractions);
    RUN_TEST(test_detection_series_gap_inside_a_pulse);
    RUN_TEST(test_detection_series_off_in_other_modes);
    RUN_TEST(test_detection_series_switch_mid_series_starts_over);
    RUN_TEST(test_detection_series_min_rise_and_scale);
    RUN_TEST(test_relax_gate_off_never_skips);
    RUN_TEST(test_relax_gate_counts_only_after_relaxing);
    RUN_TEST(test_ws_peer_ipv4_mapped_is_shown_as_ipv4);
    RUN_TEST(test_ws_peer_other_ipv6_is_left_to_inet_ntop);
    RUN_TEST(test_ws_peer_too_small_a_buffer_is_refused);
    RUN_TEST(test_ws_peer_self);
    RUN_TEST(test_stop_grab_button_after_stop_is_ignored);
    RUN_TEST(test_stop_grab_button_before_stop_is_ignored);
    RUN_TEST(test_stop_grab_next_push_counts);
    RUN_TEST(test_stop_grab_without_stop_ignores_nothing);
    RUN_TEST(test_press_screen_same_screen_counts);
    RUN_TEST(test_press_screen_any_change_is_seen);
    RUN_TEST(test_press_screen_buttons_are_apart);
    RUN_TEST(test_press_screen_unseen_start_counts);
    RUN_TEST(test_save_report_good_save_shows_nothing);
    RUN_TEST(test_save_report_every_broken_promise_is_shown);
    RUN_TEST(test_save_report_knob_saves_show_the_first_failure_only);
    RUN_TEST(test_button_combo_alone_is_a_hold);
    RUN_TEST(test_button_combo_stays_after_the_other_is_let_go);
    RUN_TEST(test_button_combo_next_push_is_new);
    RUN_TEST(test_utf8_can_show_western_letters_only);
    RUN_TEST(test_utf8_offset_keeps_letters_whole);
    RUN_TEST(test_wake_press_click_on_a_dark_screen_is_swallowed_whole);
    RUN_TEST(test_wake_press_second_click_counts);
    RUN_TEST(test_wake_press_hold_from_dark_opens_nothing);
    RUN_TEST(test_wake_press_without_down_is_swallowed_alone);
    RUN_TEST(test_wake_press_on_an_active_screen_passes);
    RUN_TEST(test_wake_press_stop_is_never_swallowed);
    RUN_TEST(test_wake_press_buttons_caught_with_it_are_swallowed);
    RUN_TEST(test_wake_press_caught_also_after_its_hold);
    RUN_TEST(test_wake_press_other_button_after_a_short_tap_counts);
    RUN_TEST(test_wake_press_stop_caught_with_it_still_stops);
    RUN_TEST(test_wake_press_lost_end_is_forgotten_once_up);
    RUN_TEST(test_wake_press_tick_is_right_across_the_clock_wrap);
    RUN_TEST(test_plugin_config_int_range);
    RUN_TEST(test_plugin_config_whole);
    RUN_TEST(test_plugin_config_lock);
    RUN_TEST(test_plugin_config_off_stops_motor);
    RUN_TEST(test_control_lock_owner_turned_off_unlocks);
    RUN_TEST(test_control_lock_other_plugin_turned_off_keeps_lock);
    RUN_TEST(test_control_lock_without_owner_never_released_by_owner);
    RUN_TEST(test_control_lock_escape_clears_owner);
    RUN_TEST(test_control_lock_long_names_compare_cut);
    RUN_TEST(test_control_lock_reason_is_never_cut_inside_a_character);
    RUN_TEST(test_control_lock_owner_cut_inside_a_character_still_matches);
    RUN_TEST(test_control_lock_seq_moves_on_each_change);
    RUN_TEST(test_control_lock_held_by);
    RUN_TEST(test_control_lock_snapshot_is_a_copy);
    RUN_TEST(test_control_lock_publish_last_report_is_the_state);
    RUN_TEST(test_control_lock_publish_once_when_unchanged);
    RUN_TEST(test_plugin_live_heap_floor);
    RUN_TEST(test_plugin_live_codes);
    RUN_TEST(test_plugin_live_box_normal_round);
    RUN_TEST(test_plugin_live_box_withdrawn_before_taken);
    RUN_TEST(test_plugin_live_box_abandoned_while_running);
    RUN_TEST(test_plugin_live_box_abandon_after_finish_or_before_take);
    RUN_TEST(test_oled_level_lit_restores_u8g2_init_values);
    RUN_TEST(test_oled_level_dim_lowers_contrast_precharge_and_vcomh);
    RUN_TEST(test_inflation_percent_rounds_and_bounds);
    RUN_TEST(test_inflation_status_boundaries);
    RUN_TEST(test_inflation_tracker_settles_then_holds_while_motor_runs);
    RUN_TEST(test_inflation_tracker_smooths_a_short_clench);
    RUN_TEST(test_plugin_parts_members_and_split_sections);
    RUN_TEST(test_plugin_parts_strings_and_brackets);
    RUN_TEST(test_plugin_parts_not_walked);
    RUN_TEST(test_plugin_parts_duplicate_sections);
    RUN_TEST(test_knob_light_set_stores_and_forwards);
    RUN_TEST(test_knob_light_report_rate);
    RUN_TEST(test_knob_light_show_runs_through);
    RUN_TEST(test_knob_light_show_yields);
    RUN_TEST(test_knob_light_no_direct_hal_calls);
    RUN_TEST(test_name_cut_short_names_are_copied_whole);
    RUN_TEST(test_name_cut_long_names_end_at_the_limit);
    RUN_TEST(test_name_cut_never_splits_a_character);
    RUN_TEST(test_name_cut_small_buffers);
    // test_ramp_stop.c
    RUN_TEST(test_ramp_stop_ramps_from_min_to_max);
    RUN_TEST(test_ramp_stop_ramp_time_0_is_full_speed_at_once);
    RUN_TEST(test_ramp_stop_min_above_max_holds_max);
    // test_motor_speed_range.c
    RUN_TEST(test_motor_speed_range_min_above_max_is_lowered_to_max);
    RUN_TEST(test_motor_speed_range_min_equal_to_max_is_kept);
    RUN_TEST(test_motor_speed_range_normal_values_are_unchanged);
    RUN_TEST(test_tscode_speed_percentage_in_range);
    RUN_TEST(test_tscode_speed_percentage_out_of_range);
    RUN_TEST(test_tscode_speed_plain_values);
    // test_menu_history.c
    RUN_TEST(test_menu_history_back_from_slot_0_wraps_to_the_last);
    RUN_TEST(test_menu_history_forward_wraps_to_slot_0);
    RUN_TEST(test_menu_history_back_then_forward_is_the_same_slot);
    // test_update_feed.c
    RUN_TEST(test_update_feed_reads_the_image_url_of_a_real_feed);
    RUN_TEST(test_update_feed_skips_members_of_the_wrong_type);
    RUN_TEST(test_update_feed_version_and_date_only_as_strings);
    RUN_TEST(test_update_feed_length_is_capped_before_allocating);
    RUN_TEST(test_update_feed_version_text);
    RUN_TEST(test_update_feed_channel);
    RUN_TEST(test_update_feed_only_status_200_is_the_file);
    RUN_TEST(test_update_feed_deep_nesting_is_refused_before_parsing);
    // test_ble_tx_retry.c
    RUN_TEST(test_ble_tx_sent);
    RUN_TEST(test_ble_tx_out_of_memory_and_busy_are_retried);
    RUN_TEST(test_ble_tx_retries_slow_down);
    RUN_TEST(test_ble_tx_not_connected_and_other_errors_are_not_retried);
    // test_ble_tx_queue.c
    RUN_TEST(test_ble_tx_queue_command_names);
    RUN_TEST(test_ble_tx_queue_newest_of_a_kind_waits);
    RUN_TEST(test_ble_tx_queue_two_motors_both_get_their_stop);
    RUN_TEST(test_ble_tx_queue_every_kind_gets_its_turn);
    RUN_TEST(test_ble_tx_queue_last_written_is_last_sent);
    RUN_TEST(test_ble_tx_queue_characteristic_and_response_are_part_of_the_kind);
    RUN_TEST(test_ble_tx_queue_full_drops_the_oldest);
    RUN_TEST(test_ble_tx_queue_retry_keeps_the_place_and_counts_per_frame);
    RUN_TEST(test_ble_tx_queue_newer_write_while_one_is_being_sent);
    RUN_TEST(test_ble_tx_queue_lengths);
    RUN_TEST(test_ble_tx_queue_random_order);
    // test_wifi_backoff.c
    RUN_TEST(test_wifi_backoff_starts_at_5_s_and_doubles);
    RUN_TEST(test_wifi_backoff_stays_at_60_s);
    RUN_TEST(test_wifi_backoff_never_shrinks);
    // test_phone_link.c
    RUN_TEST(test_phone_frame_size);
    RUN_TEST(test_phone_frame_encode_vectors);
    RUN_TEST(test_phone_frame_decode_vectors);
    RUN_TEST(test_phone_frame_round_trip_every_mtu);
    RUN_TEST(test_phone_frame_reset_frees_a_message_in_progress);
    RUN_TEST(test_phone_info_vectors);
    RUN_TEST(test_phone_live_vectors);
    RUN_TEST(test_phone_live_write_vectors);
    RUN_TEST(test_phone_advertising_vectors);
    RUN_TEST(test_phone_uuids_match_the_vectors);
    RUN_TEST(test_phone_lease_vectors);
    RUN_TEST(test_phone_lease_time_is_held_to_its_range);
    RUN_TEST(test_phone_lease_not_connected_never_stops);
    RUN_TEST(test_phone_lease_stops_once);
    RUN_TEST(test_phone_lease_old_counters_do_not_end_a_new_setmotor);
    RUN_TEST(test_phone_error_texts_match_the_vectors);
    RUN_TEST(test_phone_command_allow_list);
    RUN_TEST(test_phone_stop_access_vectors);
    RUN_TEST(test_phone_store_full_refuses_phones_and_trims_for_toys);
    RUN_TEST(test_phone_toy_trim_picks_the_oldest_unconnected_toy);
    RUN_TEST(test_phone_toy_trim_never_picks_a_phone);
    RUN_TEST(test_phone_gate_connect);
    RUN_TEST(test_phone_gate_security_timer);
    RUN_TEST(test_phone_gate_after_encryption);
    RUN_TEST(test_phone_gate_refuses_a_new_pairing_with_a_listed_identity);
    RUN_TEST(test_phone_store_guard);
    RUN_TEST(test_phone_store_delete_guard);
    RUN_TEST(test_phone_addr_eq);

    // test_wifi_join.c
    RUN_TEST(test_wifi_join_a_full_name_and_key_are_copied_whole);
    RUN_TEST(test_wifi_join_shorter_texts_are_followed_by_zeros);
    RUN_TEST(test_wifi_join_tells_a_wrong_password_from_a_missing_network);
    RUN_TEST(test_wifi_join_the_most_telling_failure_stands);

    // test_wifi_level.c
    RUN_TEST(test_wifi_level_four_levels);
    RUN_TEST(test_wifi_level_does_not_flicker_at_a_limit);

    // test_https_setup.c
    RUN_TEST(test_https_setup_ports);
    RUN_TEST(test_https_setup_knows_a_certificate_and_a_key);
    RUN_TEST(test_https_setup_refuses_ssl_without_its_files);

    // test_http_server.c
    RUN_TEST(test_http_server_ssl_without_usable_files_starts_nothing);
    RUN_TEST(test_http_server_ssl_start_failing_starts_nothing);
    RUN_TEST(test_http_server_ports);
    RUN_TEST(test_http_server_task_is_on_core_0);
    RUN_TEST(test_http_server_says_while_it_is_being_stopped);
    RUN_TEST(test_http_server_ssl_files_by_name);

    // test_plugin_title.c
    RUN_TEST(test_plugin_title);
    RUN_TEST(test_plugin_about_found);
    RUN_TEST(test_plugin_about_none);
    RUN_TEST(test_plugin_about_reads_no_further);
    RUN_TEST(test_plugin_about_warning_id);
    RUN_TEST(test_plugin_update_offers);
    RUN_TEST(test_plugin_update_list_failures);
    RUN_TEST(test_plugin_update_runs_on_one_connection);
    RUN_TEST(test_plugin_update_wrong_files_are_passed_over);
    RUN_TEST(test_plugin_update_the_files_own_permissions_decide);
    RUN_TEST(test_plugin_update_the_files_own_warning_decides);
    RUN_TEST(test_plugin_update_stops_when_the_connection_goes);
    RUN_TEST(test_plugin_update_without_the_card);
    RUN_TEST(test_plugin_install_places);
    RUN_TEST(test_plugin_install_failures_keep_the_old_file);
    RUN_TEST(test_plugin_install_power_cut_in_a_folder);
    RUN_TEST(test_plugin_install_power_cut_flat_file);
    RUN_TEST(test_plugin_install_power_cut_new_plugin);
    RUN_TEST(test_plugin_install_power_cut_beside_an_old_removal);
    RUN_TEST(test_plugin_install_restore_leaves_the_rest);
    RUN_TEST(test_plugin_list_reads);
    RUN_TEST(test_plugin_list_cut_short);
    RUN_TEST(test_plugin_list_broken);
    RUN_TEST(test_plugin_list_limits);
    RUN_TEST(test_plugin_list_random_damage);
    RUN_TEST(test_plugin_version_order);
    RUN_TEST(test_plugin_firmware_fits);
    RUN_TEST(test_plugin_permissions_new);
    RUN_TEST(test_input_gate_turn_before_a_stop_does_not_count);
    RUN_TEST(test_input_gate_turn_read_with_the_stop_button_does_not_count);
    RUN_TEST(test_input_gate_a_whole_push_is_ignored);
    RUN_TEST(test_input_gate_a_lost_release_does_not_reach_the_next_push);
    RUN_TEST(test_input_gate_stop_always_counts);
    RUN_TEST(test_input_gate_a_push_under_way_at_a_stop_is_ignored);
    RUN_TEST(test_input_gate_stop_held_across_a_stop_counts);

    // test_motor_output.c
    RUN_TEST(test_motor_output_passes_speeds);
    RUN_TEST(test_motor_output_stop_has_the_last_word);
    RUN_TEST(test_motor_output_off_during_an_update);
    RUN_TEST(test_motor_output_no_memory_no_pulses);
    RUN_TEST(test_motor_output_control_step_makes_late_edges);
    RUN_TEST(test_motor_output_stop_ends_the_pulses);
    RUN_TEST(test_motor_output_late_callback_after_a_stop);
    RUN_TEST(test_motor_output_pulses_switch_the_speed_set);

    // test_motor_pulse.c
    RUN_TEST(test_motor_pulse_limits);
    RUN_TEST(test_motor_pulse_without_pulses_is_the_motor);
    RUN_TEST(test_motor_pulse_every_rhythm_on_time);
    RUN_TEST(test_motor_pulse_a_little_late);
    RUN_TEST(test_motor_pulse_after_a_hold_up);
    RUN_TEST(test_motor_pulse_changes_count_from_the_next_beat);
    RUN_TEST(test_motor_pulse_motor_off_and_on);
    RUN_TEST(test_motor_pulse_motor_off_and_on_at_random);
    RUN_TEST(test_motor_pulse_set_and_ended_while_it_runs);
    RUN_TEST(test_motor_pulse_average_for_toys);

    // test_motor_control.c
    RUN_TEST(test_motor_control_who_may_pulse);
    RUN_TEST(test_motor_control_every_stop_ends_pulses);
    RUN_TEST(test_motor_control_manual_mode_keeps_a_steady_speed);
    RUN_TEST(test_motor_control_another_plugin_takes_a_pulsed_motor);
    RUN_TEST(test_motor_control_a_pulsing_plugin_that_fails);
    RUN_TEST(test_motor_control_a_plugin_ends_its_pulses);
    RUN_TEST(test_motor_control_toys_get_the_average);
    RUN_TEST(test_motor_control_a_plugins_stop_in_a_control_step_counts);
    RUN_TEST(test_motor_control_a_pulsed_motor_taken_in_a_control_step_is_off);
    return UNITY_END();
}
