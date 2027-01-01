//! Small inline stroke icons rendered through GPUI's SVG alpha mask.

macro_rules! icon {
    ($name:ident, $body:literal) => {
        pub const $name: &[u8] = concat!(
            r#"<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="black" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">"#,
            $body,
            "</svg>"
        )
        .as_bytes();
    };
}

/// Upper orange slash of the FastCi mark (alpha mask, tinted by the UI).
pub const LOGO_TOP: &[u8] = br##"<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 96 96"><path d="M36 18H86L70 36H29Z" fill="black"/></svg>"##;
/// Lower cream slash of the FastCi mark (alpha mask, tinted by the UI).
pub const LOGO_BOTTOM: &[u8] = br##"<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 96 96"><path d="M27 42H68L52 60H38L31 78H13Z" fill="black"/></svg>"##;

icon!(
    REFRESH,
    r#"<path d="M21 12a9 9 0 1 1-2.64-6.36"/><path d="M21 3v6h-6"/>"#
);
icon!(
    SUN,
    r#"<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.93 4.93l1.41 1.41M17.66 17.66l1.41 1.41M2 12h2M20 12h2M4.93 19.07l1.41-1.41M17.66 6.34l1.41-1.41"/>"#
);
icon!(
    MOON,
    r#"<path d="M21 12.8A9 9 0 1 1 11.2 3a7 7 0 0 0 9.8 9.8z"/>"#
);
icon!(
    SEARCH,
    r#"<circle cx="11" cy="11" r="7"/><path d="m20 20-3.5-3.5"/>"#
);
icon!(X, r#"<path d="M18 6 6 18M6 6l12 12"/>"#);
icon!(CHEVRON_RIGHT, r#"<path d="m9 18 6-6-6-6"/>"#);
icon!(CHEVRON_DOWN, r#"<path d="m6 9 6 6 6-6"/>"#);
icon!(CHEVRON_LEFT, r#"<path d="m15 18-6-6 6-6"/>"#);
icon!(
    FOLDER,
    r#"<path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/>"#
);
icon!(
    EXTERNAL,
    r#"<path d="M14 4h6v6"/><path d="M20 4 10 14"/><path d="M9 5H6a2 2 0 0 0-2 2v11a2 2 0 0 0 2 2h11a2 2 0 0 0 2-2v-3"/>"#
);
icon!(
    COPY,
    r#"<rect x="9" y="9" width="11" height="11" rx="2"/><path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1"/>"#
);
icon!(CHECK, r#"<path d="m5 12 4 4L19 6"/>"#);
icon!(
    LOCK,
    r#"<rect x="4" y="11" width="16" height="10" rx="2"/><path d="M8 11V7a4 4 0 0 1 8 0v4"/>"#
);
icon!(
    CPU,
    r#"<rect x="6" y="6" width="12" height="12" rx="2"/><rect x="10" y="10" width="4" height="4"/><path d="M9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4"/>"#
);
icon!(
    SERVER,
    r#"<rect x="3" y="4" width="18" height="7" rx="2"/><rect x="3" y="13" width="18" height="7" rx="2"/><path d="M7 7.5h.01M7 16.5h.01"/>"#
);
icon!(
    GRAPH,
    r#"<circle cx="5" cy="6" r="2"/><circle cx="19" cy="6" r="2"/><circle cx="12" cy="18" r="2"/><path d="M7 6h10M6.2 7.7l4.6 8.6M17.8 7.7l-4.6 8.6"/>"#
);
icon!(PLAY, r#"<path d="m7 4 13 8-13 8z"/>"#);
icon!(STOP, r#"<rect x="6" y="6" width="12" height="12" rx="1"/>"#);
icon!(
    ALERT,
    r#"<path d="M12 3 2.5 20h19z"/><path d="M12 9v5"/><path d="M12 17h.01"/>"#
);
icon!(
    INFO,
    r#"<circle cx="12" cy="12" r="9"/><path d="M12 11v5"/><path d="M12 8h.01"/>"#
);
icon!(TERMINAL, r#"<path d="m5 7 5 5-5 5"/><path d="M12 17h7"/>"#);
icon!(PLUS, r#"<path d="M12 5v14M5 12h14"/>"#);
icon!(
    CLOCK,
    r#"<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>"#
);
icon!(
    LAYERS,
    r#"<path d="m12 3 9 5-9 5-9-5z"/><path d="m3 13 9 5 9-5"/>"#
);
icon!(
    DATABASE,
    r#"<ellipse cx="12" cy="5" rx="8" ry="3"/><path d="M4 5v7c0 1.7 3.6 3 8 3s8-1.3 8-3V5"/><path d="M4 12v7c0 1.7 3.6 3 8 3s8-1.3 8-3v-7"/>"#
);
icon!(ACTIVITY, r#"<path d="M3 12h4l3-8 4 16 3-8h4"/>"#);
icon!(
    POWER,
    r#"<path d="M12 2v10"/><path d="M18.4 6.6a9 9 0 1 1-12.8 0"/>"#
);
icon!(
    USERS,
    r#"<path d="M16 21v-2a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4v2"/><circle cx="9" cy="7" r="4"/><path d="M22 21v-2a4 4 0 0 0-3-3.87M16 3.13a4 4 0 0 1 0 7.75"/>"#
);
