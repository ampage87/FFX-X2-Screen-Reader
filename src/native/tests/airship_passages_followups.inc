void airshipPassageFixtures() {
    struct Expected { const char* script; unsigned length,checksum,worker,category; int room; const wchar_t* label; unsigned entries; };
    const Expected expected[] = {
        {"hiku0000",42244,0xffb34f6f,26,1,-2,L"Exit 3",0x10},
        {"hiku0000",42244,0xffb34f6f,27,1,-2,L"Exit 4",0x10},
        {"hiku0000",42244,0xffb34f6f,29,1,-2,L"Elevator up. Confirm to ride",0x14},
        {"hiku0000",42244,0xffb34f6f,30,1,-2,L"Elevator down. Confirm to ride",0x14},
        {"hiku0200",21789,0x858fecc9,20,1,-2,L"Exit 3",0x10},
        {"hiku0200",21789,0x858fecc9,22,1,-2,L"Exit 4",0x10},
        {"hiku0200",21789,0x858fecc9,23,1,-2,L"Exit 5",0x10},
        {"hiku0200",21789,0x858fecc9,24,1,-2,L"Exit 6",0x10},
        {"hiku0500",80410,0x733360dc,23,1,-2,L"Exit 3",0x10},
        {"hiku0500",80410,0x733360dc,25,1,-2,L"Exit 4",0x10},
        {"hiku0500",80410,0x733360dc,26,1,-2,L"Exit 5",0x10},
        {"hiku0500",80410,0x733360dc,27,1,-2,L"Exit 6",0x10},
        {"hiku0500",80410,0x733360dc,28,1,-2,L"Exit 7",0x10},
        {"hiku0500",80410,0x733360dc,29,1,-2,L"Exit 8",0x10},
        {"hiku2000",13902,0x2372f284,14,1,-2,L"Exit 3",0x10},
        {"hiku2000",13902,0x2372f284,15,1,-2,L"Exit 4",0x10},
        {"hiku2000",13902,0x2372f284,17,1,-2,L"Elevator up. Confirm to ride",0x14},
        {"hiku2000",13902,0x2372f284,18,1,-2,L"Elevator down. Confirm to ride",0x14},
        {"bvyt0900",37649,0x97fd6083,30,1,209,L"Exit 1",0x40},
        {"stbv0000",19861,0xada03b86,26,1,208,L"Exit 1",0x10},
        {"nagi0000",225132,0x6722a493,26,6,-1,L"Chocobo Jump Spot to Remiem Temple",0x4},
        {"nagi0000",225132,0x6722a493,27,6,-1,L"Chocobo Jump Spot to Calm Lands field",0x4},
        {"nagi0000",225368,0x42b3fc26,26,6,-1,L"Chocobo Jump Spot to Remiem Temple",0x4},
        {"nagi0000",225368,0x42b3fc26,27,6,-1,L"Chocobo Jump Spot to Calm Lands field",0x4},
        {"mihn0400",26029,0x0a4e9ec7,14,6,-1,L"Chocobo Jump Spot to one treasure chest",0x4},
        {"mihn0500",22292,0x6ea0c80d,7,6,-1,L"Chocobo Jump Spot to one treasure chest",0x4},
        {"mihn0500",22292,0x6ea0c80d,8,6,-1,L"Chocobo Jump Spot to two treasure chests",0x4},
        {"nagi0000",225132,0x6722a493,2,5,-1,L"Your parked chocobo",0x4},
        {"nagi0000",225368,0x42b3fc26,2,5,-1,L"Your parked chocobo",0x4},
        {"mihn0000",78638,0xe51c8943,2,5,-1,L"Your parked chocobo",0x4},
        {"mihn0200",59050,0x1bf1ac2d,2,5,-1,L"Your parked chocobo",0x4},
        {"mihn0400",26029,0x0a4e9ec7,3,5,-1,L"Your parked chocobo",0x4},
        {"mihn0500",22292,0x6ea0c80d,3,5,-1,L"Your parked chocobo",0x4},
        {"mihn0600",65421,0x69009061,2,5,-1,L"Your parked chocobo",0x4},
        {"mihn0700",36795,0x91ea212b,2,5,-1,L"Your parked chocobo",0x4},
    };
    for(const auto& item:expected) {
        AtelScript script; script.name=item.script; script.codeLength=item.length; script.checksum=item.checksum;
        const auto catalog=navigationCatalog(script);
        const auto target=navigationTarget(catalog,item.worker);
        check(catalog && target && target->worker==item.worker && target->category==item.category &&
            target->room==item.room && target->properName==-1 && target->identity==2 &&
            std::wstring(target->label)==item.label && target->entries.words[0]==item.entries,
            "supplemental passage requires exact script identity and preserves authored target contract");
        auto changedLength=script; ++changedLength.codeLength;
        check(!navigationCatalog(changedLength),"supplemental passage rejects changed script length");
        auto changedChecksum=script; changedChecksum.checksum^=1;
        check(!navigationCatalog(changedChecksum),"supplemental passage rejects changed script checksum");
        check(!navigationTarget(catalog,0xffffffffu),"supplemental passage leaves unknown workers uncatalogued");
    }
}