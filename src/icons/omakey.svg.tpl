<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Omakey</title>
  <desc>Omakey's two keycaps on the theme's accent tile, drawn by Omarchy's icon set renderer.</desc>
  <defs>
    <linearGradient id="tile" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
    <linearGradient id="cap" x1="0" y1="0" x2="0" y2="1">
      <stop stop-color="{{ icon_body }}"/>
      <stop offset="1" stop-color="{{ icon_shadow }}"/>
    </linearGradient>
  </defs>

  <rect x="24" y="36" width="464" height="464" rx="110" fill="{{ icon_shadow }}"/>
  <rect x="24" y="24" width="464" height="464" rx="110" fill="url(#tile)"/>

  <rect x="88" y="72" width="224" height="224" rx="56" fill="url(#cap)"
        stroke="{{ icon_edge }}" stroke-width="12"/>
  <circle cx="200" cy="184" r="52" fill="none" stroke="{{ icon_mark }}" stroke-width="36"/>

  <rect x="200" y="216" width="224" height="224" rx="56" fill="url(#cap)"
        stroke="{{ icon_edge }}" stroke-width="12"/>
  <path d="M264 272 V388 M264 330 L368 272 M264 330 L368 388"
        stroke="{{ icon_mark }}" stroke-width="32" stroke-linecap="round"
        stroke-linejoin="round" fill="none"/>
</svg>
