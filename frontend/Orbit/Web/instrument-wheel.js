function drawInstrumentWheel(wheel,path){
    path(wheel,'M112 1h12v2h2v20h-2v2h-12v-2h-2V3h2z','var(--face)')
    path(wheel,'M110 3h3v20h-3zM123 3h3v20h-3zM113 22h10v3h-10z','#cdcbbf')
    path(wheel,'M113 6h10v2h-10zM113 18h10v2h-10z','#8a8890')
    path(wheel,'M110 11h16v4h-16z','var(--signal)')
}
