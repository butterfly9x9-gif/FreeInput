// Verification bundles alone may select an isolated mock workspace.
export const realBackend=import.meta.env.MODE!=='verification'||(!new URLSearchParams(location.search).has('main-review')&&!new URLSearchParams(location.search).has('test')&&!new URLSearchParams(location.search).has('gyro-review')&&!new URLSearchParams(location.search).has('touch-review'));
