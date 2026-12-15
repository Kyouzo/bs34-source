

import builtins

# Load data
try:
    import gclient.data.lobby_item_data
    import gclient.data.gun_skin_template_data
    import gclient.util.gun_skin_util
    from gclient.util.gun_skin_util import IHallItem
    print("Data modules loaded successfully")
except ImportError as e:
    print(f"Failed to import data modules: {e}")
    exit()

# Load all lobby items
lobby_data = gclient.data.lobby_item_data
template_data = gclient.data.gun_skin_template_data

# Get the actual data containers like the original script
LobbyData = lobby_data.data
GunSkinTemplateData = template_data.data

print(f"Loaded {len(LobbyData)} items from lobby_data and {len(GunSkinTemplateData)} templates")

# Gun skin and guise sub types
GUN_SKIN_ITEM_TYPES = {110, 120, 130, 140, 150, 160, 170}
GUN_GUISE_ITEM_TYPES = {510, 520, 530, 540, 550, 560, 570, 580, 590}

# Build mappings using template data for proper gun-specific filtering
GunIdToSkinItemIds = {}
GunIdToGuiseItemIds = {}

print("Building template_id to item_id mapping...")

# Create reverse mapping from template_id to item_id like original
TemplateIdToItemId = {}
TemplateIdToSubType = {}
for item_id, item_info in LobbyData.items():
    try:
        if hasattr(item_info, 'get'):
            sub_type = item_info.get('sub_type', 0)
            if sub_type in GUN_SKIN_ITEM_TYPES:
                skin_info = item_info.get('skin')
                if skin_info and hasattr(skin_info, 'get'):
                    template_id = skin_info.get('template_id')
                    if template_id:
                        TemplateIdToItemId[int(template_id)] = item_id
                        TemplateIdToSubType[int(template_id)] = sub_type
            elif sub_type in GUN_GUISE_ITEM_TYPES:
                guise_info = item_info.get('guise')
                if guise_info and hasattr(guise_info, 'get'):
                    template_id = guise_info.get('template_id')
                    if template_id:
                        TemplateIdToItemId[int(template_id)] = item_id
                        TemplateIdToSubType[int(template_id)] = sub_type
    except:
        continue

print(f"Mapped {len(TemplateIdToItemId)} template_ids to item_ids")

# Build gun-specific mappings using template data
for template_id, template_info in GunSkinTemplateData.items():
    try:
        if hasattr(template_info, 'get'):
            gun_id = template_info.get('gun_id')
            if gun_id and template_id in TemplateIdToItemId:
                item_id = TemplateIdToItemId[template_id]
                sub_type = TemplateIdToSubType.get(template_id, 0)
                
                if sub_type in GUN_SKIN_ITEM_TYPES:
                    if gun_id not in GunIdToSkinItemIds:
                        GunIdToSkinItemIds[gun_id] = set()
                    GunIdToSkinItemIds[gun_id].add(item_id)
                    
                elif sub_type in GUN_GUISE_ITEM_TYPES:
                    if gun_id not in GunIdToGuiseItemIds:
                        GunIdToGuiseItemIds[gun_id] = set()
                    GunIdToGuiseItemIds[gun_id].add(item_id)
    except:
        continue

print(f"Built mappings for {len(GunIdToSkinItemIds)} guns with skins and {len(GunIdToGuiseItemIds)} guns with guises")

# Store original functions BEFORE hooking them
OrigGetAllGunSkins = gun_skin_util.GetAllGunSkinItemList
OrigGetWarehouseGunGuises = gun_skin_util.GetWarehouseGunGuiseItemList

# Cache for parsed GUIDs
ParsedSkinGuids = {}
ParsedGuiseGuids = {}

def parse_real_guids_from_skins(gun_id):
    """Parse real GUIDs from original GetAllGunSkinItemList function"""
    try:
        # Call ORIGINAL function to get real items with GUIDs
        original_items = OrigGetAllGunSkins(gun_id, include_mall=True, need_random=True, include_locked=True)
        guid_map = {}
        
        for item in original_items:
            if hasattr(item, 'item_id') and hasattr(item, 'guid') and item.guid:
                guid_map[item.item_id] = item.guid
        
        ParsedSkinGuids[gun_id] = guid_map
        print(f"Parsed {len(guid_map)} real skin GUIDs for gun_id {gun_id}")
        return guid_map
        
    except Exception as e:
        print(f"Error parsing skin GUIDs for gun_id {gun_id}: {e}")
        return {}

def parse_real_guids_from_guises(gun_id):
    """Parse real GUIDs from original GetWarehouseGunGuiseItemList function"""
    try:
        # Call ORIGINAL function to get real items with GUIDs
        original_items = OrigGetWarehouseGunGuises(gun_id, need_random=True)
        guid_map = {}
        
        for item in original_items:
            if hasattr(item, 'item_id') and hasattr(item, 'guid') and item.guid:
                guid_map[item.item_id] = item.guid
        
        ParsedGuiseGuids[gun_id] = guid_map
        print(f"Parsed {len(guid_map)} real guise GUIDs for gun_id {gun_id}")
        return guid_map
        
    except Exception as e:
        print(f"Error parsing guise GUIDs for gun_id {gun_id}: {e}")
        return {}

def make_real_hall_item(item_id, guid_cache):
    item = IHallItem()
    item.item_id = item_id
    item.expire_time = 0
    
    # Use parsed GUID if available
    if item_id in guid_cache:
        item.guid = guid_cache[item_id]
        return item
    
    # If no GUID found, generate one using the same pattern as real GUIDs
    if guid_cache:
        # Get a real GUID as template and modify it
        template_guid = list(guid_cache.values())[0]
        # Change last few characters to make it unique but keep same pattern
        import random
        import string
        new_suffix = ''.join(random.choice(string.ascii_letters + string.digits) for _ in range(4))
        item.guid = template_guid[:-4] + new_suffix
        return item
    
    # Fallback: generate 16-char alphanumeric GUID (like real ones: afdPpQ8PQzb0ZSvt)
    import random
    import string
    item.guid = ''.join(random.choice(string.ascii_letters + string.digits) for _ in range(16))
    return item

print("Setting up hooks...")

# Hook the gun skin utility functions
try:
    print("Installing GetAllGunSkinItemList hook...")
    def _LocalGetAllGunSkins(gun_id, include_mall=False, need_random=True, include_locked=True):
        print(f"GetAllGunSkinItemList called with gun_id: {gun_id}")
        Items = []
        
        # Parse real GUIDs first
        skin_guids = parse_real_guids_from_skins(gun_id)
        
        # Add ALL items with real GUIDs (parsed or generated)
        if gun_id in GunIdToSkinItemIds:
            for ItemId in sorted(GunIdToSkinItemIds[gun_id]):
                item = make_real_hall_item(ItemId, skin_guids)
                if item:  # Only add if item was created successfully
                    Items.append(item)
        
        print(f"Returning {len(Items)} gun skins for gun_id {gun_id}")
        return Items
    gun_skin_util.GetAllGunSkinItemList = _LocalGetAllGunSkins
    print("GetAllGunSkinItemList hook installed")
except Exception as e:
    print(f"Failed to install GetAllGunSkinItemList hook: {e}")

try:
    print("Installing GetWarehouseGunGuiseItemList hook...")
    def _LocalGetWarehouseGunGuises(gun_id, need_random=True):
        print(f"GetWarehouseGunGuiseItemList called with gun_id: {gun_id}")
        Items = []
        
        # Parse real GUIDs first
        guise_guids = parse_real_guids_from_guises(gun_id)
        
        # Add ALL items with real GUIDs (parsed or generated)
        if gun_id in GunIdToGuiseItemIds:
            for ItemId in sorted(GunIdToGuiseItemIds[gun_id]):
                item = make_real_hall_item(ItemId, guise_guids)
                if item:  # Only add if item was created successfully
                    Items.append(item)
        
        print(f"Returning {len(Items)} gun guises for gun_id {gun_id}")
        return Items
    gun_skin_util.GetWarehouseGunGuiseItemList = _LocalGetWarehouseGunGuises
    print("GetWarehouseGunGuiseItemList hook installed")
except Exception as e:
    print(f"Failed to install GetWarehouseGunGuiseItemList hook: {e}")

# Hook ownership checks
try:
    print("Installing ownership hooks...")
    avatar = builtins.genv.avatar
    if avatar:
        print(f"Avatar found: {avatar}")
        
        # Add items to avatar inventory
        if not hasattr(avatar, 'gun_guise_info'):
            avatar.gun_guise_info = {}
        for gun_id in range(1, 50):
            if gun_id in GunIdToGuiseItemIds and len(GunIdToGuiseItemIds[gun_id]) > 0:
                first_guise = list(GunIdToGuiseItemIds[gun_id])[0]
                avatar.gun_guise_info[str(gun_id)] = first_guise
        print("Added guises to avatar inventory")
        
        # Hook CheckGunSkinOwned
        if hasattr(gun_skin_util, 'CheckGunSkinOwned'):
            OrigCheckGunSkinOwned = gun_skin_util.CheckGunSkinOwned
            def _LocalCheckGunSkinOwned(item_id):
                return True  # Always return True for unlocked items
            gun_skin_util.CheckGunSkinOwned = _LocalCheckGunSkinOwned
            print("CheckGunSkinOwned hook installed")
        else:
            print("CheckGunSkinOwned method not found")
            
    else:
        print("Avatar not found")
except Exception as e:
    print(f"Failed to install ownership hooks: {e}")

# Hook CallServer for equip methods only
try:
    print("Installing CallServer hook...")
    avatar = builtins.genv.avatar
    if avatar and hasattr(avatar, 'CallServer'):
        OrigCallServer = avatar.CallServer
        
        def _LocalCallServer(method, *args, **kwargs):
            # Filter out spam methods
            spam_methods = ['OnUploadNetLatency', 'HallPingServer', 'OnTracerouteServer', 'SendElkLog', 'ClientSALog']
            if method in spam_methods:
                return OrigCallServer(method, *args, **kwargs)
            
            # Only print important methods
            if method in ['EquipGunSkin', 'EquipGunGuise', 'ArmGun']:
                print(f"CallServer intercepted: method={method}")
                for i, arg in enumerate(args):
                    print(f"  a{i} = {arg}")
            
            # Intercept equip calls
            if method == 'EquipGunSkin' and len(args) >= 2:
                gun_id, skin_item_id = args[0], args[1]
                print(f"EquipGunSkin intercepted: gun_id={gun_id}, skin_item_id={skin_item_id}")
                return {'result': 1, 'msg': 'success'}
            elif method == 'EquipGunGuise' and len(args) >= 2:
                gun_id, guise_item_id = args[0], args[1]
                print(f"EquipGunGuise intercepted: gun_id={gun_id}, guise_item_id={guise_item_id}")
                if not hasattr(avatar, 'gun_guise_info'):
                    avatar.gun_guise_info = {}
                avatar.gun_guise_info[str(gun_id)] = guise_item_id
                return {'result': 1, 'msg': 'success'}
            
            # Allow ArmGun to pass through normally (with real GUIDs it should work)
            elif method == 'ArmGun':
                return OrigCallServer(method, *args, **kwargs)
            
            # Call original for other methods
            return OrigCallServer(method, *args, **kwargs)
        
        avatar.CallServer = _LocalCallServer
        print("CallServer hook installed")
    else:
        print("CallServer method not found")
except Exception as e:
    print(f"Failed to install CallServer hook: {e}")


print(f"Unlocked skins for {len(GunIdToSkinItemIds)} guns")
print(f"Unlocked guises for {len(GunIdToGuiseItemIds)} guns")
