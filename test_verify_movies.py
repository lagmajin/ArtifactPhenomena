from verify_movies import temporal_stats


def test_reports_adjacent_changes_and_hold_length():
    # Three one-pixel frames: two equal frames followed by one changed frame.
    assert temporal_stats(bytes([7, 7, 12]), 1, 3) == (2.5, 5, 1)


def test_single_frame_has_zero_temporal_change():
    assert temporal_stats(bytes([99]), 1, 1) == (0.0, 0.0, 0)


test_reports_adjacent_changes_and_hold_length()
test_single_frame_has_zero_temporal_change()
print("verify_movies temporal diagnostics: ok")
