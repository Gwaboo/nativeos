// Read the same host records used by dispatch. A sensor has no DMA grant.
// An idle or draining binding may still own one until hardware stops.
static ModuleCounts module_counts(ChannelCount *channels){
    ModuleCounts result={.loaded=modules.count,.isolation=vtd_status()};
    if(!result.loaded)return result;
    for(unsigned i=0;i<MAX_DEVICES;i++){
        const Module *m=modules.slot[i];
        if(!m)continue;
        count_channel(channels,&m->channel);
        result.quarantined+=!!m->quarantined;
        if(!m->port.dev)continue;
        result.dma++;
        if(m->port.page&&vtd_owned(m->port.dev,(uintptr_t)m->port.page))
            result.isolated++;
    }
    return result;
}
