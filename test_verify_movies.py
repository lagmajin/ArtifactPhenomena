from verify_movies import temporal_stats


def test_reports_adjacent_changes_and_hold_length():
    # Four one-pixel frames: a three-frame hold followed by a change.
    assert temporal_stats(bytes([7, 7, 7, 12]), 1, 4) == (5 / 3, 5, 3)


def test_single_frame_has_zero_temporal_change():
    assert temporal_stats(bytes([99]), 1, 1) == (0.0, 0.0, 1)


test_reports_adjacent_changes_and_hold_length()
test_single_frame_has_zero_temporal_change()
print("verify_movies temporal diagnostics: ok")
